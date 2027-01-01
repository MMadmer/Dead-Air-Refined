// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The vegetation core (docs/dead-air/TREES.md, SHRUBS.md): what the core (da_veg.cpp), the level's plants - its trees
// and its bushes, one SpeedTree mesh path (da_trees.cpp) - and the bushes' data (da_shrubs.cpp) share. One set of frame
// buffers (the instance records, the bushes' bends, the species and season tables), one latch, one grid walk with
// frustum and occlusion tests; the plants bring their data, their models and their choice of levels.
#pragma once

#include "da_grass_data.h"
#include "xrRender_console.h"
#include "xrCommon/xr_fnv.h"
#include "xrCore/Tuning.h"
#include "xrEngine/da_season.h"

#include <atomic>
#include <functional>

namespace xray::render
{
struct DaVegRays; // da_veg.h
class CBackend;
class CRenderVisual;
class FHierrarhyVisual;
class FTreeVisual;

namespace da_veg
{
// A vector of the packing's maths.
namespace vec
{
struct V3
{
    float x{}, y{}, z{};
};
inline V3 v3(float x, float y, float z) { return {x, y, z}; }
inline V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V3 operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float length(V3 a) { return std::sqrt(dot(a, a)); }
inline V3 normalize(V3 a, V3 fallback = {0.f, 1.f, 0.f})
{
    const float l = length(a);
    return l > 1e-8f ? a * (1.f / l) : fallback;
}
} // namespace vec

// ---- The layout of the shaders' buffers (r3\da_shrub_common.h, r3\da_tree_mesh_bend.h mirror every number here) ------
constexpr u32 kInstRec = 112, kAxisRec = 32;
// The bounding sphere's margin for the sway: the wind bends a crown about its trunk by a part of its size (r3\da_tree_mesh_cut.cs
// CUT_SWAY).
constexpr float kSwayMargin = 1.1f;
// L_SCALE of lod.vs (2 x 1.55): the facets' vertex hemisphere light times this, then r__lod_hemi (lod.ps).
constexpr float kLodScale = 3.1f;
// The species rows of the one tables buffer: the shrubs' first, the trees' after them (a record's species is 8 bits).
constexpr u32 kShrubSpecies = 48, kTreeSpecies = 80, kSpecies = kShrubSpecies + kTreeSpecies;
constexpr u32 kProfF4 = 12, kSeasF4 = 16;
// The cards of the leaves' layers (fill_cards), after the species.
constexpr u32 kLeafLayers = 256, kCardF4 = 4;
constexpr u32 kTabSeas = kSpecies * kProfF4, kTabCards = kTabSeas + kSpecies * kSeasF4, kTabTotal = kTabCards + kLeafLayers * kCardF4;
// The frame's instances at most.
constexpr u32 kMaxInstances = 16384;
// The bushes' bends (r3\da_tree_mesh_bend.h): an axis's record, the most records of a frame and of the nearest bushes' a
// frame back, the axes a group bends, a job's record and the most jobs.
constexpr u32 kBendRec = 48, kBendMax = 1u << 18, kBendPrevMax = 1u << 17, kBendRun = 64, kBendJobRec = 16;
constexpr u32 kMaxBendJobs = kMaxInstances + kBendMax / kBendRun;
// The deformed motion vectors' reach (m; r3\da_shrub_common.h SHRUB_MV_NEAR).
constexpr float kBendPrevReach = 15.f;
// The culling grid's cell (m).
constexpr float kCell = 32.f;
// Instance record flags (word 12, bits 8..15): a dead plant, a tree (its limbs' and its trunk's sway; a bush bends by
// its axes), a Red Forest pine's dead rust-red needles kept all year; the word's top byte a young tree's spring lead (its
// share of the trees' policy's, r3\da_shrub_common.h shrub_spring).
constexpr u32 kInstDead = 1, kInstTree = 2, kInstRed = 4;
// What a mesh draws (r__dbg_trees).
enum MeshPart : u32
{
    mpWood,
    mpLeaf,
    mpBloom
};
// Passes: the view, the sun cascades, the rain's occlusion map (the crowns from above).
constexpr u32 kCascades = 3, kRainPass = 1 + kCascades, kPasses = kRainPass + 1;

struct PlantSight
{
    float fade_band, lamp_reach;
    xr_vector<xr_string> not_ground;

    void Read(const Tuning::Section& in)
    {
        in(fade_band, "fade_band", 0.001f, 1.f);
        in(lamp_reach, "lamp_reach");
        in(not_ground, "not_ground");
    }
};
inline const Tuning::Table<PlantSight> g_plant_sight{"engine_plants"};

struct PlantTextures
{
    shared_str leaf, leaf_relief, bark, bark_relief;

    void Read(const Tuning::Section& in)
    {
        in(leaf, "leaf");
        in(leaf_relief, "leaf_relief");
        in(bark, "bark");
        in(bark_relief, "bark_relief");
    }
};
inline const Tuning::Table<PlantTextures> g_plant_textures{"engine_plants_textures"};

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
// arguments), what else it is bound as (bind, a gvk::BindFlag); init may be null.
bool make_buffer(GpuBuffer& b, u32 bytes, const void* init, bool uav = false, bool srv = true, u32 misc = 0, pcstr name = nullptr,
    u32 bind = 0);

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

// A leaf's kind: a blade, a compound leaf (a rachis with its leaflets), a conifer's needles.
enum LeafKind : u32
{
    lkSimple,
    lkCompound,
    lkNeedles
};

// (What a section leaves out comes from [engine_plants_species] where it is not neutral: parse_species.)
struct Species
{
    bool used{};
    shared_str name;
    float height[2]{}; // the real plant's height range (m)
    LeafKind leaf_kind{lkSimple};
    // The flowers and the fruits they set: the share of the leaves' anchors that bear one - or how many a square metre of
    // the crown's surface bears (bloom_m2, a bush's key) -, its size and the fruit's (m),
    // none below bloom_from of the crown's height, its hang (1 down, -1 up), at the shoots' tips (more where the crown is
    // lit) or along them; the catkins.
    bool bloom_tip{true};
    float bloom_share{}, bloom_m2{}, bloom_size{}, bloom_from{}, bloom_droop{}, fruit_size{};
    float bloom_floret{}, bloom_width{}; // a flower of an inflorescence (its diameter, m), a long one's breadth over its length
    float catkin_share{}, catkin_m2{}, catkin_len{}, catkin_droop{1.f};
    // The leaves' season order over the crown: the height's weight in it and the shade's (1: the inner leaves first).
    float autumn_order[2]{};
    u32 classes{};             // stock classes it stands in for (bit per class, the population's)
    float dead{};              // share of the plants standing dead (no leaves, grey wood)
    float spread_days{};       // phenology spread between plants (days)
    // Drawing (the profile rows, r3\da_shrub_common.h shrub_prof); evergreen (0/1) only tells a conifer.
    float translucency{}, gloss{}, flutter{};
    float under_light{}, under_blue{}, jitter_value{}, jitter_hue{};
    float bloom_shape{}, petals{}, fruit_shape{}, fruits{1.f};
    float catkin_shape{}, twig_gloss{}, evergreen{};
    // The texture layers (row 5, tools/shrubs/textures): the first and the last of the species' leaves, the bark layer
    // and its lichen; the leaf layer's coverage of its square (row 6 w).
    float leaf_tex[2]{};
    float bark_tex{}, lichen{}, leaf_cover{};
    // The bark texture as the species wears it (rows 6 y, 7, 8 w), its prickles' colour (row 8).
    float young_relief{}, bark_tint[3]{1.f, 1.f, 1.f}, bark_contrast{1.f}, bark_scale{1.f}, prickle_colour[3]{};
    // The young growth's flush on its upper, sunlit side (row 9: linear rgb and its share).
    float twig_blush[4]{};
    // Trees: the radius (m) under which the wood wears the young twig's skin, not its bark (row 10 w; 0 none).
    float twig_r{};
    float autumn_mix[4]{};
    // Trees (row 11): the upper bark's layer (-1 none) and the zone it takes over in (height above the ground in
    // metres; the wood's radius in metres: bark_zone_mode age, 1; shares of the tree's height above the ground: share,
    // 2 - a young tree's rough foot as low as its height asks), 4 more where the upper bark takes the lower's ridges
    // first (bark_zone_order ridges: a poplar's smooth bark over its rough foot, the fissures left as dark lenses).
    float bark_tex_upper{-1.f}, bark_zone[2]{}, bark_zone_age{};
    // Row 6: the share of its leaves a sapling keeps withered through the winter, the last to fall (a young oak's, a
    // hornbeam's; an old tree keeps a twelfth of it); the upper bark's tile scale (-1: the lower's).
    float marcescent{}, bark_scale_upper{-1.f};
    // Row 3 w: how far one plant's crop falls short of the best one's (0 every plant alike .. 0.95: some next to bare).
    float crop_spread{};
    DaSeasonCurve keys[skCount];
    DaColourCurve colours[scCount];
};

// Parses a species section into s (every key of a shrub section, and the trees' own); class_bits maps the section's
// `classes` list to the data's class bits (null: none).
void parse_species(const CInifile::Sect& sect, Species& s, u32 (*class_bits)(pcstr list));
// Profile rows (kProfF4) and season rows (kSeasF4) of species S at the day; lead: the days a young tree's spring leads by
// (season rows 3 w, 4 w and 5 w: the leaf out, growth and fall then while that day has more leaves on, else today's).
void fill_cards(Fvector4* rows);
void fill_profile(const Species& S, Fvector4* rows);
void fill_season(const Species& S, float day, Fvector4* rows, float lead = 0.f);

struct Community
{
    bool used{};
    shared_str name;
    u32 count{};
    u8 species[20]{};
    float share[20]{};
};
// "species = id:share, ..." against the data's species (by_name: a row or -1).
void parse_community(const CInifile::Sect& sect, Community& c, u32 max_species, s32 (*by_name)(pcstr name));

// The SpeedTree models a species wears: the .st9 files of meshes\da\<folder> its key names, as "<folder>\<file>" after the
// ones `out` has.
void read_models(const CInifile::Sect& sect, pcstr key, pcstr folder, pcstr species, xr_vector<shared_str>& out);

// The row from `from` up to `to` that is in use under the name; -1 without one.
template <typename Row>
s32 row_by_name(const Row* rows, u32 from, u32 to, pcstr name)
{
    for (u32 i = from; i < to; ++i)
        if (rows[i].used && !xr_stricmp(rows[i].name.c_str(), name))
            return s32(i);
    return -1;
}

// The base texture of a level's shader string ("shader/texture,texture2"); empty without one.
void base_texture(pcstr shader, string_path& out);

// The INI helpers of the data files.
void read_float(const CInifile::Sect& s, pcstr key, float& out);
void read_floats(const CInifile::Sect& s, pcstr key, float* out, u32 n);

// ======================================================================================================
// Templates and instances
// ======================================================================================================
// One look of one species: a SpeedTree model standing for it, its measures in the model's own space.
struct Template
{
    u32 species{};
    float height{}, width{};
    Fvector centre{}; // the bounding sphere
    float radius{};
    Fvector lo{}, hi{};
    // A tree's: the top of its wood on the collision (da_trees.cpp collide), its trunk's radius at the root.
    float climb_top{}, trunk_r{};
    // A bush's axes in the axis buffer, and how many of them have a level under 1 .. kAxisLevels (they go by their levels).
    static constexpr u32 kAxisLevels = 4;
    u32 axis_first{}, axes[kAxisLevels]{};
};

struct Instance
{
    u32 tmpl{};
    u32 species{}; // the tables' row
    bool bush{};
    float hemi{1.f}, sun{1.f};
    u16 seed{};
    s8 pheno{};
    bool dead{};
    Fsphere bound{};
    Fbox box{};
    float row[3][4]{}; // template -> world
    // The element sizes' scale (the cube root of the transform's determinant), a tree's wind root among its stock parts,
    // its height above its root (the stock trunk profile's), the top of its wood on the collision above the root (world).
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

// What a frame latches.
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
    // The wind motors' rows as the shaders get them (r3\da_wind_motors.h), now [0] and a frame back [1]: positions,
    // parameters (two matrices of four rows each) and the live rows.
    Fmatrix wm_pos[2][2]{}, wm_par[2][2]{};
    u32 wm_n[2]{};
};

// The runs the frame's walk is cut into for the workers (da_veg.cpp build_frame).
constexpr u32 kFrameSinks = 12;
// The run this thread is walking, ~0u outside the workers' walks: what view() and cascade() produce goes to the run's own
// lists, by the instance's index, until the runs merge in the walk's order.
u32 frame_run();

// The level's plants: their models on the GPU, their instances and the grid over them, their frame's lists. The core
// walks the grid and calls them for each instance a pass needs.
class Population
{
public:
    virtual ~Population() = default;

    bool loaded{}, active{}, detached{}, failed{};
    bool growing{}; // a level loads: what follows of its steps has plants to make
    xr_vector<Template> templates;
    xr_vector<Instance> instances;
    xr_vector<Cell> cells;
    xr_vector<u32> cell_items;
    Fvector2 grid_origin{};
    u32 grid_x{}, grid_z{};
    u32 grid_margin{}; // the cells an instance's box reaches past its own (build_grid)
    float max_height[2]{}; // the tallest tree's and the tallest bush's (m)
    GpuBuffer axes_b;      // the bushes' axes
    // The frame: each instance's record (or ~0u), the instances the workers' walk asked one for (frame_record).
    xr_vector<u32> frame_slot;
    xr_vector<u8> frame_want;
    u32 cascades{}; // the sun cascades the plants cast into this frame
    u32 cascades_drawn{}; // of them, the ones whose maps are drawn this frame (a bit a cascade; a kept map takes nothing)
    xr_vector<std::pair<float, u32>> view_order;  // the frame's instances in view, by distance
    struct Caster
    {
        u32 cascade, instance;
        float share; // of its shadow, 1 whole
    };
    xr_vector<Caster> cascade_order; // the frame's instances that cast into the cascades
    // r__gpu_log: the CPU time of the frame's choice since the last line.
    std::atomic<u64> cpu_ticks{};
    std::atomic<u32> cpu_frames{};

    // Run k of the walk merged into the frame's lists.
    virtual void merge_run(u32 k) = 0;
    // A level's loading (da_veg.cpp da_veg_level_load), in this order; the ones marked (job) are done beside the main line.
    // The first that finds nothing to grow, or the plants off, says so in the log and ends the growing.
    // (job) The data; `shaders`: the plants' shader files ship.
    virtual void read_kinds(bool shaders) = 0;
    // (job) The models of the level's own community: they are known by the level's name.
    virtual void read_own_models() = 0;
    // The stock models the plants stand in for, from the census.
    virtual void find_places() = 0;
    // (job) The models of the other species that may come to stand there.
    virtual void read_other_models() = 0;
    // Each place's species. False: nothing grows here.
    virtual bool choose() = 0;
    // The meshes and the instances.
    virtual void grow() = 0;
    // (job) The level's collision: the stock trees' out, the plants' in.
    virtual void collide() = 0;
    // The billboards and the grid; the stock models leave their hierarchies.
    virtual void take_places() = 0;
    // Everything of the level gone, the stock models back first.
    virtual void release() = 0;
    // The renderer's end: the species data goes too (its names are pooled strings, and the pool goes before the
    // module's statics).
    virtual void drop_data() = 0;
    // r__trees: the stock models stand replaced (out of their hierarchies) or back (QA).
    virtual bool wanted() const = 0;
    virtual void set_detached(bool detach, bool announce) = 0;
    // Whether what the card holds was made for another preset, and made anew for this one.
    virtual bool outdated() const = 0;
    virtual void refit() = 0;
    // The plants for the ray tracing scene (da_veg_rays).
    virtual void rays(DaVegRays& out) const = 0;
    // The preset's columns (0..4), from the next frame.
    virtual void apply_preset(u32 preset) = 0;
    // The species' rows of the tables at the day.
    virtual void fill_tables(float day, Fvector4* tables) = 0;
    // The far billboards in the G-buffer, after the meshes.
    virtual void render_billboards(CBackend& cmd) = 0;
    // da_veg_frame_prepare, immediate context: the frame's own lists made and uploaded, complete before the sun
    // cascades' task may draw them.
    virtual void frame_upload(CBackend& cmd) = 0;
    // Whether pass p (0 the view, 1.. a sun cascade, kRainPass the rain map) draws anything this frame, and its draws
    // (sun: the side the pass lights from, texel: its texel in metres).
    virtual bool casts(u32 pass) const = 0;
    virtual void render(CBackend& cmd, u32 pass, const Fvector& sun, float texel) = 0;
    // A sun cascade's (pass 1..) cut by its side planes (world, outward) before its map is set, or the view's (pass 0,
    // no planes) inside a break of the G-buffer another pass made: its draws then take the survivors.
    virtual void cut_cascade(CBackend& cmd, u32 pass, const Fvector4* planes) = 0;
    // The shadowed local lights (da_veg_lights_prepare): a light's choice begins (light() adds to it) and ends (true: it
    // draws some), the frame's lists go to the GPU, a light's draws.
    virtual void light_begin(const void* key) = 0;
    virtual bool light_end() = 0;
    virtual void lights_upload(CBackend& cmd) = 0;
    virtual void render_light(CBackend& cmd, const void* key, const Fvector& to_light, float texel) = 0;
    // The farthest any pass needs an instance this frame, and the cascades the plants cast into (both from the preset's
    // columns).
    virtual float reach() const = 0;
    virtual u32 frame_cascades() const = 0;
    // The frame begins (after the latch, before the walk).
    virtual void frame_begin() = 0;
    // Instance i at view distance d draws from its record (false: its billboard alone, past the frame's record cap too).
    virtual bool needs_record(u32 i, float d) const = 0;
    // How finely bush i bends at distance d (r3\da_tree_mesh_bend.h): the levels of its axes that turn, a fraction the
    // share of the last one's turn; 0 a bush too far to see it.
    virtual float bend_detail(u32 i, float d) const = 0;
    // Instance i in the view at distance d, in sun cascade c, in the rain map, in a shadowed local light. `share` of a
    // shadow: it fades out before the distance it ends at (fade_out).
    virtual void view(u32 i, float d) = 0;
    virtual void cascade(u32 c, u32 i, float share) = 0;
    virtual void rain(u32 i) = 0;
    // (A light's: px_m its map's texels a metre wide at a metre from the light, at the lamp's position.)
    virtual void light(u32 i, float px_m, const Fvector& at, float share) = 0;
    // A tree's words of its record (words 20..23: its trunk's sway).
    virtual void record_tail(u32 i, u32* words) const = 0;
};

// The level's plants (da_trees.cpp).
Population& plants();

// ======================================================================================================
// The core's services to the plants
// ======================================================================================================
const Latch& latch();
// The record of instance i this frame (written once, whichever pass asks first); ~0u when the frame's records are full.
u32 frame_record(Population& P, u32 i);
bool record_room(const Population& P, u32 i);
// The season tables of the species row (CPU side): its leaves are on, it blooms, fruits or carries catkins.
bool leafy(u32 species);
bool blooming(u32 species);
// A sun cascade's texel, metres.
float cascade_texel(u32 c);
// The culling grid over the instances.
void build_grid(Population& P);
// The tables are refilled at the next frame.
void tables_dirty();
// The frame's figures for the stats.
u32 frame_records();
u32 frame_bends();
u32 lights_cast();
u32 lights_offered();
u32 lights_near();
u32 stale_passes();
// A mesh draw: the shader's element and the vegetation's constants and buffers of pass `pass` (the instance records, the
// tables, the bushes' axes and bends); the meshes' own buffers go to slots 7 .. 10.
void mesh_begin(CBackend& cmd, const ref_shader& shader, u32 pass, const Fvector& sun, float texel);
// The SpeedTree models' shaders (r3\da_tree_mesh_*.vs over the vegetation's pixel shaders; the far levels' foliage
// without its flutter) and the view's cut (r3\da_tree_mesh_cut.cs, none without it); false: a draw's is missing.
struct MeshShaders
{
    // leaf_depth, leaf_far_depth: a map's foliage depth-only (no pixel shader), each card shrunk to its coverage. stamp: a
    // plant's shadow in a sun cascade as a card (r3\da_tree_stamp.vs).
    ref_shader wood, wood_far, wood_shadow, leaf, leaf_shadow, leaf_far, leaf_far_shadow, leaf_depth, leaf_far_depth, bloom, stamp, cut, pick;
};
bool create_mesh_shaders(MeshShaders& s);
// The view's cut of the SpeedTree models runs (r__trees_cut, its shader there).
bool mesh_cut_ready(const MeshShaders& s);
// A pass's cut of rows [row0, row0 + rows) of its table (da_trees.cpp plans_upload; r3\da_tree_mesh_cut.cs), one
// dispatch: each plant of a row's run outside `planes` (world, outward; the view's frustum when null) or, in the view,
// behind the vegetation stage's depth pyramid (r__trees_occlusion, da_hzb_build_stage) leaves it, the survivors packed
// at the run's first item in `out` and the row's draws' arguments (wood, foliage) in `args`; the view's scene targets
// set back after (a shadow map's are set after the cut by its caller). False: it did not run (the caller draws every
// item).
bool mesh_cut(CBackend& cmd, const MeshShaders& s, const GpuBuffer& items, const GpuBuffer& table, const GpuBuffer& out, const GpuBuffer& args,
    u32 row0, u32 rows, const Fvector4* planes = nullptr, bool restore = true);
// The view's leaves and flowers picked one by one (da_trees.cpp plan_picks; r3\da_tree_mesh_pick.cs), after the cut in the
// same break of the scene: `jobs` groups of the table, the runs' pieces into `out`, their draws' counts into `args`.
struct PickBuffers
{
    const GpuBuffer &items, &records, &jobs, &leaves, &sites, &out, &args, &tally;
};
void mesh_pick(CBackend& cmd, const MeshShaders& s, const PickBuffers& b, u32 jobs);
// The season tables of the frame (the billboards' bake).
Fvector4* tables();

// ======================================================================================================
// Packing helpers (the shaders' formats)
// ======================================================================================================
float smoothstep(float a, float b, float x);
// The share of a shadow that ends at the distance `end`: whole up to the band of the end, none at the end itself.
inline float fade_out(float end, float d) { return 1.f - smoothstep((1.f - g_plant_sight->fade_band) * end, end, d); }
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
u32 h2(float a, float b);
inline u32 u8f(float v) { return u32(std::lround(std::clamp(v, 0.f, 1.f) * 255.f)); }
inline u32 sn16(float v) { return u32(u16(s16(std::lround(std::clamp(v, -1.f, 1.f) * 32767.f)))); }
// A unit vector as an octahedral snorm16 pair (r3\da_shrub_common.h shrub_oct: y up).
u32 oct(const vec::V3& n);
u32 hash32(u32 x);
inline float hash01(u32 x) { return float(hash32(x) >> 8) * (1.f / 16777216.f); }
u32 pos_hash(const Fvector& p);
// ======================================================================================================
// The census of the stock models
// ======================================================================================================
// A shader string goes into a key in lower case, with its end.
u64 fnv_shader(pcstr shader, u64 h);

// One tree-format part of a stock model as level.geom holds it: its vertex range, its full-detail triangles, its level
// shader string; then its key, local box and area.
struct StockPart
{
    const FTreeVisual* visual{};
    u32 vb{}, vbase{}, vcount{}, ib{}, ibase{}, tris{}; // the buffers of level.geom and the places in them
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
    CRenderVisual* flod{};
    xr_vector<u32> parts;
    bool taken{}; // the plants replace it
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
} // namespace xray::render
