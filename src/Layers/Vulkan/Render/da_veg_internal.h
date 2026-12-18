// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The vegetation core (docs/dead-air/TREES.md, SHRUBS.md): what the core and its two populations - the procedural
// shrubs (da_shrubs.cpp) and the upgraded level trees (da_trees.cpp) - share. One set of frame buffers (instance
// records, chunks, bends, the species and season tables), one latch, one grid walk with frustum and occlusion tests,
// one chunk emission, one bend pass and the same draws in every pass; each population brings its own data, census
// classes, templates (their element, axis and aux buffers) and tier rules.
#pragma once

#include "da_shrub_gen.h"
#include "da_grass_data.h"
#include "xrRender_console.h"
#include "xrEngine/da_season.h"

#include <atomic>
#include <functional>

namespace xray::render::RENDER_NAMESPACE
{
class CBackend;
class dxRender_Visual;
class FHierrarhyVisual;
class FTreeVisual;

namespace da_veg
{
// ---- The layout of the shaders' buffers (r3\da_shrub_common.h mirrors every number here) ---------------------
constexpr u32 kRec = 32, kAxisRec = 32, kInstRec = 112, kChunkRec = 16, kChunk = 64;
// The species rows of the one tables buffer: the shrubs' first, the trees' after them (a record's species is 8 bits).
constexpr u32 kShrubSpecies = 48, kTreeSpecies = 80, kSpecies = kShrubSpecies + kTreeSpecies;
constexpr u32 kProfF4 = 20, kSeasF4 = 16;
constexpr u32 kTabSeas = kSpecies * kProfF4, kTabTotal = kTabSeas + kSpecies * kSeasF4;
// Element kinds (the shrubs' and the trees' alike).
enum ElemKind : u32
{
    kKindWood,
    kKindLeaf,
    kKindBloom,
    kKindCluster,
    kKindBlob,
    kKinds
};
// The frame's instances and chunks at most (shared by the populations).
constexpr u32 kMaxInstances = 16384, kMaxChunks = 1u << 18;
// A chunk slot's bend record (r3\da_shrub_common.h SHRUB_BEND_REC), and the most chunks the bend buffer grows to, the
// frame's and the view's a frame back (past these the vertex shaders walk the chain of axes themselves: a forest's
// shadow passes ran past 16384 chunks).
constexpr u32 kBendRec = 36, kBendMaxChunks = 1u << 15, kBendMaxViewChunks = 1u << 14;
// The plants bent by their axes (r3\da_shrub_axis_bend.cs): a plant with at least as many elements to bend this frame as
// its template has axes has each axis bent once (its chunks' slot field kChunkAxes, the record's word 24 its first axis
// record); the most axis records of a frame and of the view's a frame back, a job's record and the most jobs.
constexpr u32 kChunkAxes = 0xFFFFu, kAxisBendMax = 1u << 20, kAxisBendViewMax = 1u << 19, kAxisJobRec = 16, kMaxAxisJobs = 1u << 16;
// (A job a plant's run of 64 axes at most: every frame's fit.)
static_assert(kMaxInstances + kAxisBendMax / kChunk <= kMaxAxisJobs);
// The culling grid's cell (m).
constexpr float kCell = 32.f;
// Instance record flags (word 12, bits 8..15): a dead plant, a tree (the wide element layout, the trunk sway), a Red
// Forest pine's dead rust-red needles kept all year; the word's top byte a young tree's spring lead (its share of the
// trees' policy's, r3\da_shrub_common.h shrub_spring).
constexpr u32 kInstDead = 1, kInstTree = 2, kInstRed = 4;
// A chunk's third word: count (8) | crossfade lo (8) | hi (8) | flags; rigid: its elements take no bend of their own
// (a tree's clusters and blobs: the trunk's sway alone).
constexpr u32 kChunkRigid = 0x80000000u;
// The flags byte's low six bits: a chunk's thinning past the pixel floor - the share 1 - k/63 of its parts kept (a prefix:
// they go by importance, the outer ones first), their cover made up by the vertex shader (r3\da_shrub_cluster_vs.h).
inline u32 thin_flags(float share) { return u32(std::lround((1.f - std::clamp(share, 0.f, 1.f)) * 63.f)) << 24; }
// The aux buffer's slot (a junction record is two).
constexpr u32 kAuxSlot = 32;

// The vertex classes of the index buffer, one chunk (64 elements) each: five-, eight-, sixteen- and thirty-two-sided
// tube segments (two rings, each closing on a copy of its first vertex for the bark's wrap), a leaf's hull (base, three pairs, tip), a
// quad, a near spray's six hulls, a near needle sprig's two crossed quads, a triangle (a far leaf:
// r3\da_shrub_leaf_vs.h shrub_leaf_corner), a spray's six far leaves' triangles.
enum VertexClass : u32
{
    vcTube,
    vcTube8,
    vcLeaf8,
    vcQuad,
    vcSpray,
    vcQuad2,
    vcTube16,
    vcTube32,
    vcTri,
    vcSpray3,
    vcCount
};
// The most leaves a near spray stands as (r3\da_shrub_leaf_vs.h).
constexpr u32 kSprayLeaves = 6;
// The most groups a mesh draw takes.
constexpr u32 kMeshGroupsMax = 65535;
struct VertexClassInfo
{
    u32 verts, indices, first;
};

// The draws of a frame (r3\da_shrub_leaf_vs.h tests drLeafCut, drSprayCut and drNeedle2 by number).
enum Draw : u32
{
    drWood,
    drLeaf8,
    drLeaf4,
    drLeafCut,
    drBloom,
    drCluster,
    drBlob,
    drSpray,
    drSprayCut,
    drSpray4,   // a spray past d0: its own leaves, a textured triangle each
    drWood8,    // the wood within d0: eight-sided tubes
    drNeedle2,  // a needle sprig near: two crossed quads, a brush round its shoot
    drWood16,   // the trees' wood near: sixteen-sided tubes
    drWood32,   // a tree's trunk and main limbs at arm's length: thirty-two-sided tubes
    drWoodFar,  // the trees' far wood (r3\da_shrub_wood_far.ps): the bark's mean
    drCount
};
constexpr u32 kDrawKind[drCount] = {kKindWood, kKindLeaf, kKindLeaf, kKindLeaf, kKindBloom, kKindCluster, kKindBlob, kKindLeaf,
    kKindLeaf, kKindLeaf, kKindWood, kKindLeaf, kKindWood, kKindWood, kKindWood};
constexpr VertexClass kDrawClass[drCount] = {vcTube, vcLeaf8, vcQuad, vcTri, vcQuad, vcQuad, vcQuad, vcSpray, vcSpray,
    vcSpray3, vcTube8, vcQuad2, vcTube16, vcTube32, vcTube};
// The leaves a mesh group of a draw stands as (r3\da_shrub_common.h SHRUB_LEAF_GROUP): the draws whose elements stand as
// triangles, a leaf each; 0 the rest.
constexpr u32 mesh_group(u32 d) { return d == drLeafCut || d == drSpray4 ? 32u : 0u; }
// The order a pass's draws take the frame's chunks in: a full chunk buffer cuts the last ones, so the wood comes first,
// the foliage after (cut in the enum's order, a near tree lost its trunk and limbs and kept its twigs floating).
constexpr Draw kAppendOrder[drCount] = {drWood32, drWood16, drWood8, drWood, drWoodFar, drLeaf8, drNeedle2, drSpray, drLeaf4, drLeafCut,
    drSprayCut, drSpray4, drBloom, drCluster, drBlob};
// Passes: the view, the sun cascades, the rain's occlusion map (the crowns from above).
constexpr u32 kCascades = 3, kRainPass = 1 + kCascades, kPasses = kRainPass + 1;
// The local lights (flashlights, lamps, fires) the vegetation casts into: the shadowed ones within this distance of the
// camera, as the grass details' light shadows (r2_R_lights.cpp).
constexpr float kLightReach = 40.f;
// The crossfade band of a tier switch, as a share of its distance.
constexpr float kBand = 0.15f;
// A cut's table: its key at every 32nd of its elements, the last one's too.
constexpr u32 kRq = 33;
// The trees' GPU cut of the view (r3\da_tree_cut.cs): a candidate chunk's class - its leaves (near, quads, far by their
// own distance), its wood and its trunk with its main limbs (four draws by the sides each element needs at its own
// depth: the trunk's up to thirty-two), its clusters and blobs (one draw) -, its route's bytes (the class and four draws, three parameters), the candidate chunks a frame and the lists' words at the most (the lists past the chunk
// records in the chunk buffer: r3\da_shrub_common.h SHRUB_CUT_WORDS).
enum CutClass : u32
{
    ccLeaf,
    ccWood,
    ccTrunk,
    ccMass,
    // A shrub's element in the draw the CPU chose (p0: 0 a leaf or a spray, 1 a flower or a fruit group, 2 the wood): the
    // cut leaves out only what the vertex shaders would throw away.
    ccKeep
};
constexpr u32 kCutRoute = 16, kMaxCutChunks = 1u << 17, kMaxCutWords = 1u << 24;
// The lists' room the chunk buffer starts with; it grows to what a frame asked for (da_veg.cpp cut_reserve).
constexpr u32 kCutWordsStart = 1u << 22;
// The cut's phases of the view: the near trees first, culled against the depth the opaque world left, then the far
// ones against it with the near trees' drawn in (a near crown hides the forest behind it; da_veg_render_gbuffer), then
// the shrubs against it with every tree drawn in.
constexpr u32 kCutPhases = 3, kCutShrubs = 2;

// Trees: the tables a view or a cascade cuts the wood by (da_trees.cpp pack_tree), each a set's radii falling in its
// elements' order - the wood's three groups (levels 0-1, 2, 3) axis by axis by its thickest mean radius (a segment's
// ring is shared with the next one's beside it) -; and each group's thickest mean radius. Template metres:
// the prefix over a pass's floor over the tree's scale is every element the shaders would stand (their wire rules by
// the radius at half the floor: sub-pixel wood was most of the trees' cost, its vertices run to be thrown away), and a
// split of it by radius gives each part the sides its silhouette needs.
struct WoodCut
{
    float wood[3][kRq]{};
    float wood_r[3]{};
};

// ======================================================================================================
// GPU buffers
// ======================================================================================================
struct GpuBuffer
{
    gvk::Buffer* buf{};
    gvk::ShaderResourceView* srv{};
    gvk::UnorderedAccessView* uav{};
    u32 bytes{};
    void release()
    {
        _RELEASE(uav);
        _RELEASE(srv);
        _RELEASE(buf);
        bytes = 0;
    }
};
// A raw (ByteAddress) buffer the shaders read (srv) and a compute pass writes (uav), its misc flags (an indirect draw's
// arguments); init may be null.
bool make_buffer(GpuBuffer& b, u32 bytes, const void* init, bool uav = false, bool srv = true, u32 misc = 0, pcstr name = nullptr);

// ======================================================================================================
// Species (dead_air_x64_shrubs.ltx [shrub_species_N], dead_air_x64_trees.ltx [tree_species_N])
// ======================================================================================================
// Season scalars of a species, in the order of the GPU rows 0..2.
enum SeasonKey : u32
{
    skLeafOut,
    skLeafGrow,
    skAutumn,
    skFallen,
    skBloom,
    skBloomStage,
    skFruit,
    skRipe,
    skCatkin,
    skCatkinLen,
    skAutumnSpread,
    skFruitKeep,
    skCount
};
// Season colours, rows 3..15.
enum SeasonColour : u32
{
    scYoung,
    scSummer,
    scAutumnA,
    scAutumnB,
    scDead,
    scUnder,
    scBark,
    scTwig,
    scPetal,
    scCentre,
    scFruitUnripe,
    scFruitRipe,
    scCatkin,
    scCount
};

struct Species
{
    bool used{};
    shared_str name;
    da_shrub::Arch arch;
    float height[2]{1.f, 3.f}; // the real plant's height range (m)
    float width[2]{0.6f, 1.f}; // crown width as a share of the height
    u32 classes{};             // stock classes it stands in for (bit per class, the population's)
    float dead{};              // share of the plants standing dead (no leaves, grey wood)
    float spread_days{6.f};    // phenology spread between plants (days)
    // Drawing (profile rows 0..6, r3\da_shrub_common.h).
    float outline{}, leaflets{}, leaflet_angle{60.f}, leaflet_ratio{0.55f};
    float translucency{0.6f}, gloss{0.15f}, flutter{0.1f}, fold{0.15f};
    float under_light{1.2f}, under_blue{0.f}, jitter_value{0.08f}, jitter_hue{0.03f};
    float bloom_shape{}, petals{5.f}, fruit_shape{}, fruits{1.f};
    float catkin_shape{}, bark_rough{0.6f}, twig_gloss{0.1f}, lenticels{};
    float droop{0.1f}, needle_density{1.f}, evergreen{}, lobes{};
    // The texture layers (rows 8..10, tools/shrubs/textures): the leaf's a and b layers, the spray card, a compound
    // leaf's leaflet; the near leaf's hull (four rows: the base's width, two rows' places and widths, the tip's width);
    // the bark layer and its lichen.
    float leaf_tex[4]{0.f, 0.f, -1.f, -1.f};
    float leaf_hull[6]{1.f, 0.3333f, 1.f, 0.6667f, 1.f, 1.f};
    float bark_tex{}, lichen{};
    // The leaf and card squares over the generator's elements: length, width, start behind the base, and the clusters'
    // leaf coverage of its square (rows 11, 12).
    float leaf_fit[4]{1.f, 1.f, 0.f, 0.f}, card_fit[3]{1.f, 1.f, 0.f};
    // The bark texture as the species wears it (rows 12 w, 13, 14 w), its prickles' colour (row 14).
    float young_relief{0.25f}, bark_tint[3]{1.f, 1.f, 1.f}, bark_contrast{1.f}, bark_scale{1.f}, prickle_colour[3]{};
    // The young growth's flush on its upper, sunlit side (row 15: linear rgb and its share).
    float twig_blush[4]{};
    // The far parts' value and chroma on their open, light top against the near leaves (row 16 y, z); trees: the
    // radius (m) under which the wood wears the young twig's skin, not its bark (row 16 w; 0 none).
    float far_value{1.f}, far_chroma{1.f}, twig_r{};
    float autumn_mix[4]{0.f, 0.5f, 0.5f, 0.3f};
    // Trees (row 17): the upper bark's layer (-1 none) and the zone it takes over in (height above the ground in
    // metres; the wood's radius in metres: bark_zone_mode age, 1; shares of the tree's height above the ground: share,
    // 2 - a young tree's rough foot as low as its height asks), 4 more where the upper bark takes the lower's ridges
    // first (bark_zone_order ridges: a poplar's smooth bark over its rough foot, the fissures left as dark lenses).
    float bark_tex_upper{-1.f}, bark_zone[2]{4.f, 7.f}, bark_zone_age{};
    // Row 18: the share of its leaves a sapling keeps withered through the winter, the last to fall (a young oak's, a
    // hornbeam's; an old tree keeps a twelfth of it); the upper bark's tile scale (-1: the lower's).
    float marcescent{}, bark_scale_upper{-1.f};
    // Row 19 x: how far one plant's crop falls short of the best one's (0 every plant alike .. 0.95: some next to bare).
    float crop_spread{}, card_cover{};
    DaSeasonCurve keys[skCount];
    DaColourCurve colours[scCount];
};

// Parses a species section into s (every key of a shrub section, and the trees' own); class_bits maps the section's
// `classes` list to the population's class bits (null: none).
void parse_species(const CInifile::Sect& sect, Species& s, u32 (*class_bits)(pcstr list));
// Profile rows (kProfF4) and season rows (kSeasF4) of species S at the day; elem_area: the species' mean leaf element
// (m2) over its templates; lead: the days a young tree's spring leads by (rows 3 w, 4 w and 5 w: the leaf out, growth
// and fall then while that day has more leaves on, else today's).
void fill_profile(const Species& S, float elem_area, Fvector4* rows);
void fill_season(const Species& S, float day, Fvector4* rows, float lead = 0.f);

struct Community
{
    bool used{};
    shared_str name;
    u32 count{};
    u8 species[16]{};
    float share[16]{};
};
// "species = id:share, ..." against the population's species (by_name: an index or -1).
void parse_community(const CInifile::Sect& sect, Community& c, u32 max_species, s32 (*by_name)(pcstr name));

// The INI helpers of the data files.
pcstr skip_space(pcstr s);
void read_float(const CInifile::Sect& s, pcstr key, float& out);
void read_floats(const CInifile::Sect& s, pcstr key, float* out, u32 n);

// ======================================================================================================
// Templates and instances
// ======================================================================================================
struct Template
{
    u32 species{}, height_class{}, variant{};
    float height{}, width{};
    u32 axis_first{}, axis_count{};
    u32 first[kKinds]{}, count[kKinds]{};
    u32 wood_level[4]{}; // wood segments of level <= 0 .. 3 (the shrubs' wood by level, the trees' by group: WoodCut)
    Fvector centre{};    // the bounding sphere (template space)
    float radius{};
    float leaf_len{}, cluster_r{}, blob_r{}; // mean sizes, for the pixel floor
    // Trees: the template's first slot in the aux buffer (its junction records), the top of its wood on the collision
    // (template space: da_trees.cpp collide), the stock kind and the species' grown model it was made for.
    u32 aux_first{};
    float climb_top{};
    float leaf_area{};
    u64 kind{};
    u32 model{};
    // Trees: the template's box (template space), its trunk's radius at the root.
    Fvector lo{}, hi{};
    float trunk_r{};
    WoodCut cut{};
};

// The prefix of a set of n elements (their keys falling, rq its table) whose keys reach k_min: every one of them, a few
// past them at the most.
inline u32 key_prefix(const float (&rq)[kRq], u32 n, float k_min)
{
    if (!n || rq[kRq - 1] >= k_min)
        return n;
    u32 i = 0;
    while (i + 1 < kRq && rq[i] >= k_min)
        ++i;
    return std::min(n, (i * n + kRq - 2) / (kRq - 1));
}

// The key of element x (fractional) of a set of n elements by its table, between its 32nds.
inline float key_at(const float (&rq)[kRq], u32 n, float x)
{
    if (!n)
        return 0.f;
    const float q = std::clamp(x * float(kRq - 1) / float(n), 0.f, float(kRq - 1));
    const u32 i = std::min(u32(q), kRq - 2);
    return rq[i] + (rq[i + 1] - rq[i]) * (q - float(i));
}

// A wood set's soft end. A crown's wood is cut at multiples of the pixel floor (its leaves cover the thin limbs), so its
// prefix ended far over the shaders' wire rule and whole limbs a pixel wide blinked in and out at its end, a 32nd of
// them at once (the table's step). The elements whose key passes the cut by kWoodBand stand whole; the ones down to the
// cut shrink away by their key (read off the table), in runs of their own: out(first, count, keep), keep the run's
// shrink (1 / f^2).
constexpr float kWoodBand = 0.5f;
template <class Out>
void wood_runs(const float (&rq)[kRq], u32 n, float k_min, Out&& out)
{
    const u32 n_end = key_prefix(rq, n, k_min);
    // (QA r__veg_soft without bit 2: the hard end.)
    const u32 n_full = k_min > 0.f && (ps_r__veg_soft & 2) ? std::min(key_prefix(rq, n, k_min * (1.f + kWoodBand)), n_end) : n_end;
    if (n_full)
        out(0u, n_full, 1.f);
    if (n_end <= n_full)
        return;
    // (Eight runs over the band at the least, a chunk each at the most.)
    const u32 run = std::clamp((n_end - n_full + 7u) / 8u, 1u, kChunk);
    for (u32 a = n_full; a < n_end; a += run)
    {
        const u32 c = std::min(run, n_end - a);
        const float f = std::clamp((key_at(rq, n, float(a) + 0.5f * float(c)) - k_min) / (kWoodBand * k_min), 0.f, 1.f);
        if (f > 0.02f)
            out(a, c, 1.f / (f * f));
    }
}

struct Instance
{
    u32 tmpl{};
    u32 species{}; // the tables' row (a tree's is kShrubSpecies + its own)
    float scale_h{}, scale_w{};
    float hemi{1.f}, sun{1.f};
    u16 seed{};
    s8 pheno{};
    bool dead{};
    Fsphere bound{};
    Fbox box{};
    float row[3][4]{}; // template -> world
    // Trees: the element sizes' scale (the cube root of the transform's determinant), the stock parts' wind root, the
    // tree's height above its root (the stock trunk profile's), the top of its wood on the collision above the root
    // (world).
    float scale{1.f};
    const FTreeVisual* wind{};
    float tree_h{}, climb_top{};
    u32 placement{};
    bool red{};
    // A tree's youth (1 a sapling .. 0 a grown tree: marcescence, the juvenile phase without flowers and fruit) and its
    // spring lead (a share of the policy's days, 8 bits).
    float youth{};
    u8 lead{};
    // A tree's ground at its trunk over its root (m): the bark's zones count their heights from it - a tree on a slope
    // or sunk into it by the level stands its root a metre and more under its foot.
    float ground{};
};

struct Cell
{
    Fbox box;
    u32 first{}, count{};
};

// What a frame latches (the populations' tier distances are their own).
struct Latch
{
    u32 frame{u32(-1)};
    Fvector cam{}, fwd{}, sun{};
    float time{}, time_prev{};
    bool motion{};
    float motion_k{};
    float px_per_m{}; // render pixels per metre at 1 m of view depth
    // The wind service's field as the shaders get it now and a frame back (da_wind_field, da_wind_field_prev) and its
    // heading (da_wind_state.xy).
    Fvector4 wind_field{}, wind_field_prev{};
    float wind_hx{}, wind_hz{1.f};
    float snow{};
    // The stock trees' frame-wide sway (FTreeVisual: the wave's phase and the wind's heading times its amplitude), now
    // and a frame back.
    Fvector4 tree_wave{}, tree_wind{}, tree_wave_prev{}, tree_wind_prev{};
    float far_plane{};
};

struct ChunkRec
{
    u32 inst, first, packed, keep;
};

// The runs a population's frame walk is cut into for the workers (da_veg.cpp build_frame).
constexpr u32 kFrameSinks = 12;

// One run's share of a walk: what view() and cascade() produce goes here instead of into the population and the frame,
// and the runs are merged in the walk's order. The chunks carry the instance's index until then.
struct FrameSink
{
    struct Cut
    {
        CutClass cls;
        Draw d[4];
        u32 rec, first, n;
        float keep, lo, hi;
        u32 flags;
        float p0, p1, p2;
        u32 phase;
    };
    xr_vector<ChunkRec> chunks[kPasses][drCount];
    xr_vector<Cut> cuts;
    u32 elements[drCount]{};
    u32 seen[4]{};
    u32 cut_phase{};
    u32 index{};
};
// The run this thread is walking, null outside the workers' walks.
FrameSink* frame_sink();

// One population of the core: its templates on the GPU, its instances and their grid, its frame's chunk lists. The
// core walks the grid and calls the population for each instance a pass needs.
// ---- The foliage on now ---------------------------------------------------------------------------------------
// A thinned tier draws the first of a kind's elements - the list runs from the lit outer ones in - grown to stand for
// all of them, and each element drawn still decides by its own season orders whether it is on. Those orders follow the
// light as the list does (an old tree's lit leaves fall last, a shrub's first), so through the leaf fall the first
// elements were not the crown's mix: a crown stood full from afar and bare at hand. A thinned tier therefore draws the
// first of the elements on now.
// A template's elements of a foliage kind in bins along their list: each bin's share out under a leaf-out rank and
// staying over a fall order at the knots (255: all of them, rounded up; a part's as its soft shares,
// r3\da_shrub_mass.h).
constexpr u32 kOnBins = 20, kOnKnots = 17;
struct OnTable
{
    u32 edge[kOnBins + 1]{};
    u8 out[kOnBins][kOnKnots]{}, stay[kOnBins][kOnKnots]{};
};
// An instance's elements on now as a map from their ranks to the list's places.
struct OnMap
{
    u32 n{};
    const u32* edge{};
    float cum[kOnBins + 1]{};
    u32 at(u32 k) const;
};

class Population
{
public:
    explicit Population(u32 index) : index(index) {}
    virtual ~Population() = default;

    const u32 index;
    bool loaded{}, active{}, detached{}, failed{};
    xr_vector<Template> templates;
    // The season tables of the templates' foliage kinds (build_on_tables): a template's leaves, clusters and blobs
    // (~0u: none).
    xr_vector<OnTable> on_tables;
    xr_vector<u32> on_index;
    xr_vector<Instance> instances;
    xr_vector<Cell> cells;
    xr_vector<u32> cell_items;
    Fvector2 grid_origin{};
    u32 grid_x{}, grid_z{};
    u32 grid_margin{}; // the cells an instance's box reaches past its own (build_grid)
    float max_height{};
    GpuBuffer elems_b, axes_b, aux_b;
    // The frame: each instance's record (or ~0u), the chunks of every pass and draw, their place in the frame's chunk
    // buffer.
    xr_vector<u32> frame_slot;
    // The instances the workers' walk asked a record for (frame_record under a sink).
    xr_vector<u8> frame_want;
    xr_vector<ChunkRec> pass_chunks[kPasses][drCount];
    u32 draw_first[kPasses][drCount]{}, draw_count[kPasses][drCount]{};
    u32 elements[drCount]{};
    u32 seen[4]{};
    // The view's candidates for the trees' GPU cut (da_veg.cpp cut) by phase: their chunks, routes (four words each) and
    // elements; the phase the next cut() goes to (the tree's distance decides it).
    xr_vector<ChunkRec> cut_chunks[kCutPhases];
    xr_vector<u32> cut_routes[kCutPhases];
    u32 cut_phase{};
    u32 cut_elements{};
    u32 cut_fallback{}; // the elements the cut had no room for this frame: drawn whole, uncut
    u32 cascades{}; // the sun cascades it casts into this frame
    xr_vector<std::pair<float, u32>> view_order;   // the frame's instances in view, by distance
    xr_vector<std::pair<u32, u32>> cascade_order;  // the frame's instances in a cascade's reach (cascade, instance)
    // r__gpu_log: the CPU time of its frame's choice and chunk builds since the last line.
    std::atomic<u64> cpu_ticks{};
    std::atomic<u32> cpu_frames{};

    // A view's tier, counted for the population's stats wherever the walk runs.
    void note_seen(u32 tier)
    {
        if (FrameSink* sink = frame_sink())
            ++sink->seen[tier];
        else
            ++seen[tier];
    }
    // The phase of the next cut(), wherever the walk runs.
    u32 frame_cut_phase() const
    {
        const FrameSink* sink = frame_sink();
        return sink ? sink->cut_phase : cut_phase;
    }
    void set_frame_cut_phase(u32 phase)
    {
        if (FrameSink* sink = frame_sink())
            sink->cut_phase = phase;
        else
            cut_phase = phase;
    }
    // Run k of the walk merged: what the population keeps of its own from the walk.
    virtual void merge_sink(u32 /*k*/) {}

    // Its name in the logs.
    virtual pcstr name() const = 0;
    // Level load (da_veg.cpp da_veg_level_load): its data, the census's models it takes, their placements and species
    // (false: nothing to do on this level, or off - with its own log line; shaders: the core's shader files ship,
    // own_shaders: its own too); then, the core's GPU objects made, its templates, instances and grid (it logs its line)
    // and the detach. release: everything of the level gone, the stock models back first.
    virtual bool prepare(bool shaders, bool own_shaders) = 0;
    virtual bool pending() const = 0;
    virtual void finish_load() = 0;
    virtual void release() = 0;
    // The renderer's end: the species data goes too (its names are pooled strings, and the pool goes before the
    // module's statics).
    virtual void drop_data() = 0;
    // r__shrubs / r__trees: its stock models stand replaced (out of their hierarchies) or back (QA).
    virtual bool wanted() const = 0;
    virtual void set_detached(bool detach, bool announce) = 0;
    // The stock models it replaces, its stand-ins in the ray tracing scene.
    virtual void replaced_visuals(xr_vector<dxRender_Visual*>& out) const = 0;
    // The preset's columns (0..4), from the next frame.
    virtual void apply_preset(u32 preset) = 0;
    // Its species' rows of the tables at the day.
    virtual void fill_tables(float day, Fvector4* tables) = 0;
    // QA: draw d of pass pass left out (r__dbg_shrubs, r__dbg_trees).
    virtual bool skip_draw(u32 d, u32 pass) const = 0;
    // The G-buffer after its draws (the trees' far billboards).
    virtual void render_extra(CBackend& /*cmd*/) {}
    // CRender::Render before the bends and the G-buffer, on the immediate context with no target bound yet (the trees'
    // billboard atlas filled).
    virtual void pre_render(CBackend& /*cmd*/) {}
    // A population's own meshes (the trees' SpeedTree models, da_trees.cpp): whether pass p (0 the view, 1.. a sun
    // cascade, kRainPass the rain map) draws any this frame, and their draws in it (sun: the side the pass lights from,
    // texel: its texel in metres).
    virtual bool mesh_casts(u32 /*pass*/) const { return false; }
    virtual void render_meshes(CBackend& /*cmd*/, u32 /*pass*/, const Fvector& /*sun*/, float /*texel*/) {}
    // The shadowed local lights' meshes (da_veg_lights_prepare): a light's choice begins (light() adds to it) and ends
    // (true: it draws some), the frame's lists go to the GPU, a light's draws.
    virtual void light_begin(const void* /*key*/) {}
    virtual bool light_end() { return false; }
    virtual void lights_upload(CBackend& /*cmd*/) {}
    virtual void render_light_meshes(CBackend& /*cmd*/, const void* /*key*/, const Fvector& /*to_light*/, float /*texel*/) {}
    // The ray tracing stand-in visual (a replaced FLOD or one of its parts): the species row and template it stands
    // for, and whether its stock cards keep their look all year (dead).
    virtual bool stand_in(const dxRender_Visual* /*visual*/, u32& /*species*/, u32& /*tmpl*/, bool& /*dead*/) const { return false; }
    // The farthest any of its passes needs an instance this frame (the view's last tier, the cascades', its
    // billboards'), and the cascades it casts into (both from its preset columns).
    virtual float reach() const = 0;
    virtual u32 frame_cascades() const = 0;
    // The frame begins (after the latch, before the walk).
    virtual void frame_begin() {}
    // Instance i at view distance d draws from its record (false: the view needs none - the trees' billboards - and
    // takes it past the frame's record cap).
    virtual bool needs_record(u32 /*i*/, float /*d*/) const { return true; }
    // Instance i in the view at distance d, in sun cascade c (texel: its texel in metres), in the rain map, in a
    // shadowed local light (texel: the light's at half its reach; the main wood and the clusters into pass 0's lists).
    virtual void view(u32 i, float d) = 0;
    virtual void cascade(u32 c, u32 i, float texel) = 0;
    virtual void rain(u32 i) = 0;
    virtual void light(u32 i, float texel) = 0;
    // The population's words of instance i's record (words 20..23: zero for the shrubs).
    virtual void record_tail(u32 /*i*/, u32* /*words*/) const {}
    // The view's draws in their order (near to far for early-Z) and the shadow maps' draws.
    virtual const xr_vector<u32>& view_draws() const = 0;
    virtual const xr_vector<u32>& shadow_draws() const = 0;
};

// The populations (null while their module is off).
Population* population(u32 index);
constexpr u32 kPopShrubs = 0, kPopTrees = 1, kPops = 2;

// ======================================================================================================
// The core's services to the populations
// ======================================================================================================
const Latch& latch();
// The record of instance i of population P this frame (written once, whichever pass asks first); ~0u when the frame's
// records are full.
u32 frame_record(Population& P, u32 i);
bool record_room(const Population& P, u32 i);
// The chunks of n elements of record rec from element `first` into draw d of pass p: the share kept (its area made up
// by the shaders), the crossfade's window [lo, hi) of the element hashes, the chunk flags (kChunkRigid; a non-rigid
// chunk's bend slot goes into its keep word's upper half, da_veg.cpp number_bends).
void emit(Population& P, u32 p, u32 d, u32 rec, u32 first, u32 n, float keep, float lo, float hi, u32 flags = 0);
// A thinned set's soft end. The pixel floor draws a prefix of a set whose elements go by importance (the lit outer
// ones first); with a hard end each element at the prefix's end popped in and out, grown, as the distance moved it - a
// near crown's leaves blinking by thousands as one walked. The last kThinBand of the prefix shrinks away by rank instead.
constexpr float kThinBand = 0.3f;
// The chunks of a thinned set: the share `share` of its n elements (kept()), its last kThinBand shrinking away by rank in
// groups of their own (a group's keep word carries its shrink: the shaders grow an element by 1 / sqrt(keep)), the rest
// grown by `keep` and a little more, so the set's area holds with the band's.
void emit_thinned(Population& P, u32 p, u32 d, u32 rec, u32 first, u32 n, float share, float keep, float lo, float hi, u32 flags = 0);
// The same thinned set's runs (from its first element, how many, their keep), for a caller that emits them otherwise (the
// trees' cut of their clusters and blobs).
void thinned_runs(u32 n, float share, float keep, const std::function<void(u32 first, u32 count, float keep)>& run);
// The trees' GPU cut stands (its shaders and buffers made, r__trees_cut); the chunks of n elements of record rec from
// element `first` as the view's candidates for it: class cls, the draws its elements may take (d: by the class's rules),
// the share kept, the crossfade's window (the leaves' its lower end alone), the chunk flags and the class's parameters
// (leaves: the hulls' and the quads' ends, metres; wood: the bark's scale). Past the cut's room the CPU's choice stands
// (d[1]).
bool cut_on();
void cut(Population& P, CutClass cls, const Draw (&d)[4], u32 rec, u32 first, u32 n, float keep, float lo, float hi, u32 flags, float p0,
    float p1 = 0.f, float p2 = 0.f);
// QA: the words each of the cut's lists takes, read back and logged a frame or two later (r__trees_stats).
void cut_readback_request();
// The share of the elements the pixel floor keeps for an element of `size` metres at `px` pixels a metre.
inline float floor_keep(float size, float px, float kpx) { return std::clamp((size * px / kpx) * (size * px / kpx), 0.03f, 1.f); }
inline u32 kept(u32 n, float keep) { return n ? std::max(u32(std::ceil(float(n) * keep)), 1u) : 0u; }
// The season tables of the species row (CPU side): its leaves are on, it blooms, fruits or carries catkins.
bool leafy(u32 species);
bool blooming(u32 species);
// An instance's foliage now, as the shaders decide it (r3\da_shrub_leaf_vs.h, r3\da_shrub_mass.h: change both or
// neither); a kind's map made on its first use. No map: the list as it is - every element on, none, or a list too
// short to thin.
class Foliage
{
public:
    Foliage(const Population& P, const Instance& I);
    Foliage(const Population& P, u32 tmpl, u32 species, bool dead, bool red, float youth, float lead, float pheno);
    const OnMap* of(u32 kind);

private:
    const Population& P;
    u32 tmpl{};
    bool whole{true};
    float out{1.f}, fall{}, early{}, marc{};
    OnMap maps[3];
    u8 made[3]{};
};
// The tables of a population's templates, from its element buffer's words.
void build_on_tables(Population& P, const xr_vector<u32>& elems);
// A thinned set of a template's foliage kind (emit_thinned): the first of its elements on now.
void emit_foliage(Population& P, Foliage& fo, u32 p, u32 d, u32 rec, const Template& T, u32 kind, float share, float keep, float lo, float hi,
    u32 flags = 0);
// thinned_runs over the elements on now (no map: the list's own).
void thinned_runs(const OnMap* on, u32 n, float share, float keep, const std::function<void(u32 first, u32 count, float keep)>& run);
// A cascade's box (render_phase_sun.cpp), the rain map's reach.
float cascade_size(u32 c);
float rain_reach();
// The culling grid over the population's instances.
void build_grid(Population& P);
// The tables are refilled at the next frame (a population rebuilt its templates).
void tables_dirty();
// The frame's figures for the populations' stats; the preset; the core's GPU objects are made.
u32 frame_records();
u32 frame_chunks();
// The frame's chunks that bend (their bend slots) and the bend buffer's slots, the frame's and the view's a frame back.
u32 frame_bends();
u32 bend_capacity();
u32 bend_view_capacity();
// The frame's plants bent by their axes, their axis records and the view's of them.
u32 axis_bend_plants();
u32 axis_bend_records();
u32 axis_bend_view_records();
u32 lights_cast();
u32 lights_offered();
u32 lights_near();
u32 light_chunks(u32 population);
u32 stale_passes();
u32 preset();
bool gpu_ready();
// count quads (four vertices each, SV_VertexID 4 x quad + corner across instances of 64) with the shader element and
// constants already set (the trees' billboard atlas fill).
void draw_quads(CBackend& cmd, u32 count);
// A population's own mesh draws (the trees' SpeedTree models): the shader's element and the vegetation's constants and
// buffers of pass `pass` (the instance records, the tables); mesh_end unbinds them and the meshes' own slots 7 .. 9.
void mesh_begin(CBackend& cmd, const ref_shader& shader, u32 pass, const Fvector& sun, float texel);
void mesh_end(CBackend& cmd);
// The SpeedTree models' shaders (r3\da_tree_mesh_*.vs over the vegetation's pixel shaders; the far levels' foliage
// without its flutter) and the view's cut (r3\da_tree_mesh_cut.cs, none without it); false: a draw's is missing.
struct MeshShaders
{
    ref_shader wood, wood_far, wood_shadow, leaf, leaf_shadow, leaf_far, leaf_far_shadow, cut;
};
bool create_mesh_shaders(MeshShaders& s);
// The view's cut of the SpeedTree models runs (r__trees_cut, its shader there).
bool mesh_cut_ready(const MeshShaders& s);
// The view's cut of rows [row0, row0 + rows) of its table (da_trees.cpp cut_upload; r3\da_tree_mesh_cut.cs), one
// dispatch: each tree of a row's run out of the view or behind the vegetation stage's depth pyramid (r__trees_occlusion,
// da_hzb_build_stage) leaves it, the survivors packed at the run's first item in `out` and the row's draws' arguments
// (wood, foliage) in `args`; the scene's targets set back after. False: it did not run (the caller draws every item).
bool mesh_cut(CBackend& cmd, const MeshShaders& s, const GpuBuffer& items, const GpuBuffer& table, const GpuBuffer& out, const GpuBuffer& args,
    u32 row0, u32 rows);
// The billboards' bake (da_trees_bake.cpp): a chunk's vertices of draw d, and `chunks` chunks of it with the shader
// element, its constants and its buffers already set (the draws' own geometry); the season tables of the frame.
u32 chunk_verts(u32 d);
void draw_chunks(CBackend& cmd, u32 d, u32 chunks);
Fvector4* tables();

// ======================================================================================================
// Packing helpers (the shaders' formats)
// ======================================================================================================
float smoothstep(float a, float b, float x);
float box_distance(const Fbox& b, const Fvector& p);
// The non-empty cells of P whose boxes meet box, in the grid's order: the grid's rectangle under it, grown by the
// instances' overhang (a walk of every cell of the level took a hundred lamp faces 0.4 ms).
template <class F>
void for_cells(const Population& P, const Fbox& box, F&& f)
{
    if (P.cells.empty())
        return;
    const auto span = [&P](float lo, float hi, float origin, u32 n, u32& a, u32& b) {
        const float l = std::floor((lo - origin) / kCell), h = std::floor((hi - origin) / kCell);
        a = u32(std::clamp(l - float(P.grid_margin), 0.f, float(n - 1)));
        b = u32(std::clamp(h + float(P.grid_margin), 0.f, float(n - 1)));
    };
    u32 x0, x1, z0, z1;
    span(box.vMin.x, box.vMax.x, P.grid_origin.x, P.grid_x, x0, x1);
    span(box.vMin.z, box.vMax.z, P.grid_origin.y, P.grid_z, z0, z1);
    for (u32 z = z0; z <= z1; ++z)
        for (u32 x = x0; x <= x1; ++x)
            if (const Cell& cell = P.cells[size_t(z) * P.grid_x + x]; cell.count && cell.box.intersect(box))
                f(cell);
}
u32 f16(float v);
inline u32 h2(float a, float b) { return f16(a) | (f16(b) << 16); }
inline u32 u8f(float v) { return u32(std::lround(std::clamp(v, 0.f, 1.f) * 255.f)); }
inline u32 sn16(float v) { return u32(u16(s16(std::lround(std::clamp(v, -1.f, 1.f) * 32767.f)))); }
// A unit vector as an octahedral snorm16 pair (r3\da_shrub_common.h shrub_oct: y up), and at 12 bits a coordinate
// (shrub_oct12: 24 bits).
u32 oct(const da_shrub::V3& n);
u32 oct12(const da_shrub::V3& n);
// A leaf's side as its roll about the midrib from the level side across it, eight bits over a turn.
u32 leaf_roll8(const da_shrub::V3& dir, const da_shrub::V3& side);
u32 hash32(u32 x);
inline float hash01(u32 x) { return float(hash32(x) >> 8) * (1.f / 16777216.f); }
u32 pos_hash(const Fvector& p);
inline void put(xr_vector<u32>& out, const da_shrub::V3& p, u32 aw, u32 b0, u32 b1, u32 b2, u32 b3)
{
    out.insert(out.end(), {std::bit_cast<u32>(p.x), std::bit_cast<u32>(p.y), std::bit_cast<u32>(p.z), aw, b0, b1, b2, b3});
}

// ======================================================================================================
// The census of the stock models (one pass for both populations)
// ======================================================================================================
constexpr u64 kFnvOffset = 0xcbf29ce484222325ULL, kFnvPrime = 0x100000001b3ULL;
u64 fnv(const void* data, size_t n, u64 h = kFnvOffset);
u64 fnv_shader(pcstr shader, u64 h);

// One tree-format part of a stock model as level.geom holds it: its vertex range, its full-detail triangles, its level
// shader string; then its key, local box and area.
struct StockPart
{
    const FTreeVisual* visual{};
    u32 vb{}, vbase{}, vcount{}, ib{}, ibase{}, tris{};
    pcstr shader{};
    xr_vector<u16> indices;
    u64 key{};
    Fbox box{};
    double area{};
};
// An FLOD under a sector hierarchy whose children are all tree parts (a placed multiple-use model).
struct Candidate
{
    FHierrarhyVisual* parent{};
    dxRender_Visual* flod{};
    xr_vector<u32> parts;
    u32 taken{~0u}; // the population that replaces it
};
struct Census
{
    bool done{};
    xr_vector<Candidate> candidates;
    xr_vector<StockPart> parts;
};
// The level's census (walked and keyed once a level, on first use).
Census& census();
// Another compile of a known model: its kind's key, its local box and area (the tolerant signature).
struct FamilyRow
{
    u64 kind{};
    Fbox box{};
    double area{};
};
// The kind key of a candidate's parts (their keys sorted) if `kinds` has it, else its tolerant signature's match in
// `families` (the box within 2.5 mm, the area within 0.2 %); 0 when neither knows it.
template <class KindMap>
u64 kind_of(const Census& C, const Candidate& c, const KindMap& kinds, const std::unordered_multimap<u64, FamilyRow>& families);
// Parses "[..._families]": "<signature> = <kind key>:x0:y0:z0:x1:y1:z1:area, ..." (box in mm).
void parse_families(const CInifile::Sect& sect, std::unordered_multimap<u64, FamilyRow>& out);
// The ground under (x, z) from y_top down `span` metres: the first static triangle that is not passable, or fallback.
// The level's static ground under a point (the nearest hit down from y_top within span, past passable surfaces; with
// skip_trees past the trees' and the bushes' own collision too); fallback where nothing is hit.
float ground_at(float x, float z, float y_top, float span, float fallback, bool skip_trees = false);

// ---- implementation of kind_of ----
u64 kind_key(const Census& C, const Candidate& c);
u64 family_signature(const Census& C, const Candidate& c, Fbox& box, double& area);
template <class KindMap>
u64 kind_of(const Census& C, const Candidate& c, const KindMap& kinds, const std::unordered_multimap<u64, FamilyRow>& families)
{
    const u64 key = kind_key(C, c);
    if (kinds.find(key) != kinds.end())
        return key;
    Fbox box;
    double area = 0.0;
    const u64 sig = family_signature(C, c, box, area);
    const auto range = families.equal_range(sig);
    for (auto it = range.first; it != range.second; ++it)
    {
        const FamilyRow& f = it->second;
        bool close = std::abs(area - f.area) <= 0.002 * std::max(f.area, 1e-6);
        for (u32 i = 0; i < 3 && close; ++i)
            close = std::abs(box.vMin[i] - f.box.vMin[i]) <= 0.0025f && std::abs(box.vMax[i] - f.box.vMax[i]) <= 0.0025f;
        if (close && kinds.find(f.kind) != kinds.end())
            return f.kind;
    }
    return 0;
}

} // namespace da_veg
} // namespace xray::render::RENDER_NAMESPACE
