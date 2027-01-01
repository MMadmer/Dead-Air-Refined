#include "StdAfx.h"
#include "level/xms_level_dress.h"
#include "Common/LevelGameDef.h"
#include "base/ai_space.h"
#include "object/ParticlesObject.h"
#include "xrScriptEngine/script_process.hpp"
#include "xrScriptEngine/script_engine.hpp"
#include "object/Level.h"
#include "level/level_air.h"
#include "object/game_cl_base.h"
#include "xrMaterialSystem/GameMtlLib.h"
#include "xrPhysics/PhysicsCommon.h"
#include "level/level_sounds.h"
#include "level/small_animals.h"
#include "run/SceneMarks.h"
#include "xrEngine/Rain.h"
#include "xrEngine/Environment.h"
#include "xrEngine/VoxelTerrain.h"
#include "level/da_snow_bake.h"
#include "xrXms/xms_level_things.h"
#include "level/level_particles.h"
#include "xrCore/Threading/ParallelFor.hpp"
#include "xrCore/Tuning.h"
#include "Common/LevelStructure.hpp"
#include "xrSound/SoundRender_Environment.h"

#include <array>
#include "xrCDB/xr_area.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrEngine/env/DrawnWater.h"
#include "xrEngine/env/Openness.h"
#include "xrEngine/env/Water.h"
#include "xrEngine/env/Weather.h"
#include "xrEngine/gametype_chooser.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"

namespace
{
// Worst case triangles inspected per pass. Every shipped level fits under it and is swept whole;
// the stride only ever engages on something far denser, and a water body tessellated into
// hundreds of triangles survives it anyway.
constexpr u32 water_sweep_budget = 1u << 18;
// Cells per axis over the water extent - one down-ray per cell that holds water, so a thousand
// picks at the absolute worst and in practice a couple of dozen. The resolution also decides how
// finely two ponds can be told apart, which is why it is not the dozen it started at: a Zone
// level is about a kilometre across, so this is a cell every thirty metres.
constexpr int water_grid = 32;

struct LevelWater
{
    float bed_within, bed_from, shore_most, deep, floor_from, floor_to, floor_above_bed;
    int puddle_rounds;

    void Read(const Tuning::Section& in)
    {
        in(bed_within, "bed_within");
        in(bed_from, "bed_from");
        // The sweep to the banks only ever grows away from its seeds, so what is nearer than this comes out exact.
        in(shore_most, "shore_most");
        // A full relaxation over the grid is thousands of sweeps; some tens settle every basin small enough to hold a
        // puddle, and keep this a load-time cost rather than a stall.
        in(puddle_rounds, "puddle_rounds", 0, 10'000);
        in(deep, "deep");
        in(floor_from, "floor_from");
        in(floor_to, "floor_to");
        in(floor_above_bed, "floor_above_bed");
    }
};
const Tuning::Table<LevelWater> g_level_water{"engine_level_water"};

struct LevelWaterKinds
{
    float one_sheet, width_at, width_of_it, running_width, running_length;
    float indoor_share, indoor_height, open_sky, wall_within;
    u32 indoor_points;
    int walls, looked_through;

    void Read(const Tuning::Section& in)
    {
        in(one_sheet, "one_sheet");
        in(width_at, "width_at", 0.f, 1.f);
        in(width_of_it, "width_of_it");
        in(running_width, "running_width");
        in(running_length, "running_length");
        in(indoor_points, "indoor_points");
        in(indoor_share, "indoor_share");
        in(indoor_height, "indoor_height");
        in(open_sky, "open_sky");
        in(wall_within, "wall_within");
        in(walls, "walls", 0, 4);
        in(looked_through, "looked_through");
    }
};
const Tuning::Table<LevelWaterKinds> g_level_water_kinds{"engine_level_water_kinds"};

struct RandomSounds
{
    u32 first_after;

    void Read(const Tuning::Section& in) { in(first_after, "first_after"); }
};
const Tuning::Table<RandomSounds> g_random_sounds{"engine_level_sounds_start"};

struct water_cell
{
    Fvector top; // highest liquid centroid seen in this cell
    Fbox2 span;  // XZ footprint of the liquid actually found here, not the cell's own rectangle
    int body;    // which connected sheet this cell belongs to, -1 until the flood fill runs
    bool used;
};

// The level's sound environments with the modules' boxes beside them, handed to the sound engine
// as one geometry in the level's own format. A box's faces look outward: a ray straight down from
// above the box meets a front face - the outer environment -, from inside it a back face - the
// inner one -, which is how the sound engine reads the level's own.
void set_sound_environments(ISoundScene* scene, IReader* level, const xr_vector<XMS::LevelSoundEnv>& boxes)
{
    SoundEnvironment_LIB* library = Engine.Sound.get_env_library();
    if (!library)
    {
        if (!boxes.empty())
            Msg("! [level things] the game has no sound environments: %u boxes of the modules are left out",
                u32(boxes.size()));
        if (level)
            scene->set_geometry_env(level);
        return;
    }
    xr_vector<xr_string> names;
    xr_vector<Fvector> verts;
    xr_vector<CDB::TRI> tris;
    if (level)
    {
        IReader* named = level->open_chunk(0);
        IReader* geometry = level->open_chunk(1);
        if (named && geometry && geometry->length() >= sizeof(hdrCFORM))
        {
            while (!named->eof())
            {
                string256 name;
                named->r_stringZ(name, sizeof(name));
                names.emplace_back(name);
            }
            hdrCFORM header;
            geometry->r(&header, sizeof(header));
            const u64 need = u64(header.vertcount) * sizeof(Fvector) + u64(header.facecount) * sizeof(CDB::TRI);
            if (need <= u64(geometry->elapsed()))
            {
                const auto* v = static_cast<const Fvector*>(geometry->pointer());
                const auto* t = reinterpret_cast<const CDB::TRI*>(v + header.vertcount);
                verts.assign(v, v + header.vertcount);
                tris.assign(t, t + header.facecount);
            }
        }
        if (named)
            named->close();
        if (geometry)
            geometry->close();
        // a file of the level that does not read as it should is left to its own loader
        if (tris.empty() && !names.empty())
        {
            if (!boxes.empty())
                Msg("! [level things] the level's own sound environments do not read as geometry: %u boxes of "
                    "the modules are left out",
                    u32(boxes.size()));
            scene->set_geometry_env(level);
            return;
        }
        if (tris.empty())
            names.clear();
    }
    const size_t own_names = names.size();
    const auto id_of = [&](const xr_string& name) -> int {
        for (size_t i = 0; i < names.size(); ++i)
            if (0 == xr_stricmp(names[i].c_str(), name.c_str()))
                return int(i);
        if (library->GetID(name.c_str()) < 0 || names.size() >= 0xffff)
            return -1;
        names.push_back(name);
        return int(names.size() - 1);
    };
    u32 added = 0;
    for (const XMS::LevelSoundEnv& e : boxes)
    {
        const int inner = id_of(e.inner);
        const int outer = id_of(e.outer);
        if (inner < 0 || outer < 0)
        {
            Msg("! [level things] the sound environment '%s' is none of the game's: its box is left out",
                inner < 0 ? e.inner.c_str() : e.outer.c_str());
            continue;
        }
        const Fmatrix box = e.box.transform();
        const u32 base = u32(verts.size());
        // the corners of the unit cube: bit 0 is x, bit 1 y, bit 2 z
        for (u32 corner = 0; corner < 8; ++corner)
        {
            Fvector p;
            p.set(corner & 1 ? 0.5f : -0.5f, corner & 2 ? 0.5f : -0.5f, corner & 4 ? 0.5f : -0.5f);
            box.transform_tiny(p);
            verts.push_back(p);
        }
        for (u32 axis = 0; axis < 3; ++axis)
        {
            const u32 u = 1u << ((axis + 1) % 3);
            const u32 v = 1u << ((axis + 2) % 3);
            for (u32 side = 0; side < 2; ++side)
            {
                const u32 at = side << axis;
                // around the face so that it looks along +axis; the far side is walked the other way
                u32 quad[4] = {at, at | u, at | u | v, at | v};
                if (!side)
                    std::swap(quad[1], quad[3]);
                for (const auto& corners : {std::array<u32, 3>{0, 1, 2}, std::array<u32, 3>{0, 2, 3}})
                {
                    CDB::TRI t;
                    for (u32 k = 0; k < 3; ++k)
                        t.verts[k] = base + quad[corners[k]];
                    t.dummy = (u32(inner) << 16) | u32(outer);
                    tris.push_back(t);
                }
            }
        }
        ++added;
    }
    if (!added)
    {
        if (level)
            scene->set_geometry_env(level);
        return;
    }
    hdrCFORM header{};
    header.version = CFORM_CURRENT_VERSION;
    header.vertcount = u32(verts.size());
    header.facecount = u32(tris.size());
    header.aabb.invalidate();
    for (const Fvector& p : verts)
        header.aabb.modify(p);
    CMemoryWriter merged;
    merged.open_chunk(0);
    for (const xr_string& name : names)
        merged.w_stringZ(name.c_str());
    merged.close_chunk();
    merged.open_chunk(1);
    merged.w(&header, sizeof(header));
    merged.w(verts.data(), verts.size() * sizeof(Fvector));
    merged.w(tris.data(), tris.size() * sizeof(CDB::TRI));
    merged.close_chunk();
    IReader stream(merged.pointer(), merged.size());
    scene->set_geometry_env(&stream);
    Msg("* [level things] %u sound environment boxes beside the level's %u faces (%u environments named)", added,
        u32(tris.size()) - added * 12, u32(names.size() - own_names));
}

bool is_liquid(const CDB::TRI& tri)
{
    const SGameMtl* mtl = GMLib.GetMaterialByIdx(u16(tri.face.material));
    return mtl && mtl->Flags.test(SGameMtl::flLiquid);
}

// ---- The puddle fill map ----------------------------------------------------------------------
// Baked in the same sweep, from the same detail-slot heights the bed comes from: how deep rain
// would stand at this texel once it has run downhill. Deeper than the cap reads as full - past a
// couple of hand-widths it is a pond and belongs to the water field, not to the puddle system.
// Three places decode with the cap: this bake, env::WaterFrame::PuddleAt and DA_PUDDLE_FILL_MAX in da_puddles.h.
constexpr float puddle_fill_max = env::WaterMap::fill_depth;
// The rise the relaxation gives a dammed cell over its lowest way out. A millimetre is small
// enough to leave the depth exact to the quantisation of the source heights and large enough
// that a flat basin still slopes towards its outlet instead of sitting at one value.
constexpr float puddle_fill_eps = .001f;
// Ground the detail grid never described. Neighbours drain into it, so a place the bake knows
// nothing about grows no puddle rather than a guessed one.
constexpr float puddle_no_ground = -1000.f;
// Starting head of a cell the flood has not reached down to yet.
constexpr float puddle_flooded = 1e30f;

// level.details read straight out of the VFS for its slot heightmap. CDetailManager holds the
// same file open already, but it lives behind the render DLL and the game layer has no route to
// it, so the bake parses the two fields it needs itself. The layout, the quantisation and the
// slot pitch below are DetailFormat.h's DetailHeader/DetailSlot - keep them in step.
struct detail_heightmap
{
    static constexpr u32 expect_version = 3; // DETAIL_VERSION
    static constexpr u32 slot_bytes = 16; // sizeof(DetailSlot)
    static constexpr float slot_size = 2.f; // DETAIL_SLOT_SIZE

    IReader* file{};
    IReader* body{}; // the slots lie in it
    const u8* slots{};
    u32 slot_count{};
    int size_x{}, size_z{}, offs_x{}, offs_z{};

    void open()
    {
        if (!FS.exist("$level$", "level.details"))
            return;

        string_path fn;
        FS.update_path(fn, "$level$", "level.details");
        file = FS.r_open(fn);
        if (!file)
            return;

        bool ok = false;
        if (IReader* head = file->open_chunk(0))
        {
            // version, object count, offs_x, offs_z, size_x, size_z
            if (head->length() >= 6 * sizeof(u32) && head->r_u32() == expect_version)
            {
                head->r_u32();
                offs_x = head->r_s32();
                offs_z = head->r_s32();
                size_x = head->r_s32();
                size_z = head->r_s32();
                ok = size_x > 0 && size_z > 0;
            }
            head->close();
        }
        if (!ok)
            return;

        body = file->open_chunk(2);
        if (body)
        {
            slots = static_cast<const u8*>(body->pointer());
            slot_count = u32(body->length() / slot_bytes);
        }
    }

    void close()
    {
        if (body)
            body->close();
        if (file)
            FS.r_close(file);
        body = nullptr;
        file = nullptr;
        slots = nullptr;
    }

    // Terrain base Y at a world XZ. A slot the compiler never wrote decodes to the -200 m floor
    // of the quantisation, and that zero is the only tell that the grid has no ground here.
    bool base_at(float wx, float wz, float& y) const
    {
        if (!slots)
            return false;

        const int dx = iFloor(wx / slot_size) + offs_x;
        const int dz = iFloor(wz / slot_size) + offs_z;
        if (dx < 0 || dz < 0 || dx >= size_x || dz >= size_z)
            return false;

        const u32 at = u32(dz) * u32(size_x) + u32(dx);
        if (at >= slot_count)
            return false;

        // First dword of DetailSlot: y_base is its low 12 bits, 1 unit = 20 cm from -200 m.
        // Assembled byte by byte because the chunk is not guaranteed to be dword-aligned.
        const u8* p = slots + size_t(at) * slot_bytes;
        const u32 packed = u32(p[0]) | (u32(p[1]) << 8) | (u32(p[2]) << 16) | (u32(p[3]) << 24);
        const u32 y_base = packed & 0xfffu;
        if (!y_base)
            return false;

        y = float(y_base) * .2f - 200.f;
        return true;
    }
};

// Depth of whichever measured body a point falls in. Backwards, so the smallest containing body
// wins: the array is sorted biggest first, and a puddle sitting inside a lake's bounding box
// should answer with its own depth rather than the lake's.
float water_body_depth_at(const xr_vector<env::WaterBody>& bodies, float wx, float wz)
{
    for (size_t i = bodies.size(); i-- > 0;)
    {
        const Fbox& e = bodies[i].extent;
        if (wx >= e.vMin.x && wx <= e.vMax.x && wz >= e.vMin.z && wz <= e.vMax.z)
            return bodies[i].depth;
    }
    return env::WaterBody{}.depth;
}

// Lets a row of cells down along itself: none stays higher than `step` over the one before it, nor goes under its own floor.
// Four are looked at together, and gone through one by one where any of them has to move.
template <bool Forward>
void let_down_along(float* cells, const float* floors, const int count, const float step)
{
    constexpr int before = Forward ? -1 : 1;
    const auto highest = [rise = _mm_set1_ps(step)](__m128 floor, __m128 neighbour) {
        return _mm_max_ps(floor, _mm_add_ps(neighbour, rise));
    };
    const auto one = [&](const int x) {
        _mm_store_ss(cells + x, _mm_min_ss(highest(_mm_load_ss(floors + x), _mm_load_ss(cells + x + before)), _mm_load_ss(cells + x)));
    };
    int x = Forward ? 1 : count - 2, left = count - 1;
    for (; left >= 4; left -= 4, x -= 4 * before)
    {
        const int first = Forward ? x : x - 3;
        const __m128 most = highest(_mm_loadu_ps(floors + first), _mm_loadu_ps(cells + first + before));
        if (!_mm_movemask_ps(_mm_cmpgt_ps(_mm_loadu_ps(cells + first), most)))
            continue;
        for (int k = 0; k < 4; ++k)
            one(x - k * before);
    }
    for (; left; --left, x -= before)
        one(x);
}

// Where rain would stand once it has run downhill - a Planchon-Darboux fill over the terrain
// heights the bed came from, run on the same grid so the two maps cannot disagree about ground.
//
// Every cell starts flooded to infinity except the ones water can leave through: the map border,
// the texels a water body already covers, and the ones the detail grid never described. The
// relaxation then lets each flooded cell back down to the lowest sill on any way out of it -
//     w[i] = max( terrain[i], min over the 4 neighbours of ( w[n] + eps ) )
// - and what is left standing above the terrain is the depth of the puddle that basin holds.
//
// The sweep direction alternates because one direction only carries a sill downstream of itself:
// a basin drained from the far corner would need as many passes as it is wide. Alternating
// carries a lowered cell both ways, which is what turns thousands of sweeps into tens.
void bake_puddle_fill(
    const xr_vector<env::WaterMap::Texel>& field, const xr_vector<float>& terrain, xr_vector<float>& fill)
{
    constexpr int dim = env::WaterMap::dim;
    constexpr size_t texels = size_t(dim) * size_t(dim);

    xr_vector<float> head;
    head.resize(texels);
    for (int z = 0; z < dim; ++z)
        for (int x = 0; x < dim; ++x)
        {
            const size_t at = size_t(z) * dim + size_t(x);
            const bool outlet =
                x == 0 || z == 0 || x == dim - 1 || z == dim - 1 || field[at].mask || terrain[at] <= puddle_no_ground;
            head[at] = outlet ? terrain[at] : puddle_flooded;
        }

    // A row that stood still stands until one beside it moves.
    xr_vector<u8> may_move(dim, 1);
    xr_vector<float> held(dim);
    const __m128 eps = _mm_set1_ps(puddle_fill_eps);
    for (int pass = 0, rounds = g_level_water->puddle_rounds; pass < rounds; ++pass)
    {
        bool changed = false;
        const bool forward = (pass & 1) == 0;
        for (int zi = 1; zi < dim - 1; ++zi)
        {
            const int z = forward ? zi : dim - 1 - zi;
            if (!std::exchange(may_move[z], u8(0)))
                continue;
            // An outlet sits on its own ground, and so does a cell the flood already finished draining: no sill lets
            // either down any more.
            float* const row = &head[size_t(z) * dim];
            const float* const ground = &terrain[size_t(z) * dim];
            held.assign(row, row + dim);
            // From the rows beside it and from the cell ahead, which this sweep has not come to; then from the cell behind.
            const int ahead = forward ? 1 : -1;
            const auto sill = [&](const int x) {
                return _mm_min_ps(_mm_loadu_ps(held.data() + x + ahead), _mm_min_ps(_mm_loadu_ps(row + x - dim), _mm_loadu_ps(row + x + dim)));
            };
            for (int x = 1; x < dim - 1; x += 4)
            {
                const int at = std::min(x, dim - 5);
                const __m128 out = _mm_max_ps(_mm_loadu_ps(ground + at), _mm_add_ps(sill(at), eps));
                _mm_storeu_ps(row + at, _mm_min_ps(out, _mm_loadu_ps(row + at)));
            }
            forward ? let_down_along<true>(row, ground, dim, puddle_fill_eps) : let_down_along<false>(row, ground, dim, puddle_fill_eps);
            if (memcmp(row, held.data(), dim * sizeof(float)))
            {
                may_move[z - 1] = may_move[z] = may_move[z + 1] = 1;
                changed = true;
            }
        }
        if (!changed)
            break;
    }

    fill.resize(texels);
    for (size_t at = 0; at < texels; ++at)
    {
        // A lake is not a puddle - the water field owns those texels. Neither is a cell the
        // relaxation never reached, nor one with no ground under it: unknown reads as dry, so
        // the failure mode is a missing puddle and never a puddle-coloured hillside.
        const float ground = terrain[at];
        const bool known = !field[at].mask && ground > puddle_no_ground && head[at] < puddle_flooded;
        const float depth = known ? _max(head[at] - ground, 0.f) : 0.f;
        fill[at] = _min(depth, puddle_fill_max) * (1.f / puddle_fill_max);
    }
}

// Distance to the nearest bank, defined on both sides of it: zero on every texel that touches the other class, then a
// two-pass chamfer sweep with 1 and sqrt(2) weights in metres. Off-grid neighbours count as the same class, so water running
// off the edge of the level does not grow a bank there.
void bake_shore(xr_vector<env::WaterMap::Texel>& field, const float texel)
{
    constexpr int dim = env::WaterMap::dim;
    // A cell round the map on every side: of the class beside it, and too far to be the way to a bank.
    constexpr int stride = dim + 2;
    xr_vector<u8> wet(stride * stride);
    xr_vector<float> shore(stride * stride, puddle_flooded);
    for (int z = 0; z < stride; ++z)
        for (int x = 0; x < stride; ++x)
            wet[z * stride + x] = field[size_t(std::clamp(z - 1, 0, dim - 1)) * dim + std::clamp(x - 1, 0, dim - 1)].mask != 0;
    const float farthest = g_level_water->shore_most;
    for (int z = 1; z <= dim; ++z)
        for (int x = 1; x <= dim; ++x)
        {
            const u8* const at = &wet[z * stride + x];
            const bool edge = (at[0] ^ at[-1]) | (at[0] ^ at[1]) | (at[0] ^ at[-stride]) | (at[0] ^ at[stride]);
            shore[z * stride + x] = edge ? 0.f : farthest;
        }

    const xr_vector<float> floors(dim, 0.f);
    const float side = texel, corner = texel * 1.41421356f;
    // From the row done before it, straight and across its corners; then along the row itself.
    const auto from_row = [side = _mm_set1_ps(side), corner = _mm_set1_ps(corner)](float* row, const float* done) {
        for (int x = 0; x < dim; x += 4)
        {
            const __m128 across = _mm_add_ps(_mm_min_ps(_mm_loadu_ps(done + x - 1), _mm_loadu_ps(done + x + 1)), corner);
            const __m128 way = _mm_min_ps(_mm_add_ps(_mm_loadu_ps(done + x), side), across);
            _mm_storeu_ps(row + x, _mm_min_ps(_mm_loadu_ps(row + x), way));
        }
    };
    for (int z = 1; z <= dim; ++z)
    {
        float* const row = &shore[z * stride + 1];
        from_row(row, row - stride);
        let_down_along<true>(row, floors.data(), dim, side);
    }
    for (int z = dim; z >= 1; --z)
    {
        float* const row = &shore[z * stride + 1];
        from_row(row, row + stride);
        let_down_along<false>(row, floors.data(), dim, side);
        for (int x = 0; x < dim; ++x)
            field[size_t(z - 1) * dim + size_t(x)].shore = row[x];
    }
}

// Bakes the level-wide water map: surface height, coverage, bed height and distance to the
// nearest bank, one texel every metre or so over the level's own bounding box. Everything from
// wave attenuation to the wade state reads this instead of asking the collision again, so it is
// worth a few dozen milliseconds once per level. Runs after measure_water_body has found the
// bodies, whose measured depth is the fallback where the detail grid has no ground.
void bake_water_field(CObjectSpace& space, const xr_vector<u8>& water, const env::OpennessFrame& openness, env::WaterMap& map)
{
    CDB::MODEL* model = space.GetStaticModel();
    const CDB::TRI* tris = space.GetStaticTris();
    const Fvector* verts = space.GetStaticVerts();
    if (!model || !tris || !verts)
        return;
    const u32 count = model->get_tris_count();
    if (!count) // no water without static geometry, on a voxel terrain either
        return;

    Fbox bounds = space.GetBoundingVolume();
    if (!bounds.is_valid())
        return;

    // Squared about its centre, because the field publishes a single metres-per-texel to the
    // shaders: a rectangular footprint would leave the two axes disagreeing about the scale.
    const float mid_x = .5f * (bounds.vMin.x + bounds.vMax.x);
    const float mid_z = .5f * (bounds.vMin.z + bounds.vMax.z);
    const float half = .5f * _max(_max(bounds.vMax.x - bounds.vMin.x, bounds.vMax.z - bounds.vMin.z), EPS_S);
    bounds.vMin.x = mid_x - half;
    bounds.vMax.x = mid_x + half;
    bounds.vMin.z = mid_z - half;
    bounds.vMax.z = mid_z + half;

    constexpr int dim = env::WaterMap::dim;
    const float texel = (half * 2.f) / float(dim);
    const float inv_texel = 1.f / texel;

    xr_vector<env::WaterMap::Texel> field;
    field.resize(size_t(dim) * size_t(dim));

    // Texel-index space: subtracting the half texel puts index i exactly on the centre of texel
    // i, so the coverage test is a plain point-in-triangle at integer coordinates.
    const auto to_ix = [&](float wx) { return (wx - bounds.vMin.x) * inv_texel - .5f; };
    const auto to_iz = [&](float wz) { return (wz - bounds.vMin.z) * inv_texel - .5f; };

    bool any = false;

    // Every triangle of water, unstrided - the body measurement can afford to skip one because it
    // only wants an extent and a mean, but a triangle skipped here is a hole in the map.
    for (u32 i = 0; i < count; ++i)
    {
        const CDB::TRI& tri = tris[i];
        if (!water[i])
            continue;

        const Fvector& va = verts[tri.verts[0]];
        const Fvector& vb = verts[tri.verts[1]];
        const Fvector& vc = verts[tri.verts[2]];

        const float ax = to_ix(va.x), az = to_iz(va.z);
        const float bx = to_ix(vb.x), bz = to_iz(vb.z);
        const float cx = to_ix(vc.x), cz = to_iz(vc.z);

        const float area2 = (bx - ax) * (cz - az) - (cx - ax) * (bz - az);
        // Nothing to rasterise from a triangle stood on edge; a water sheet always brings
        // horizontal ones as well.
        if (_abs(area2) < EPS_S)
            continue;
        const float inv_area = 1.f / area2;

        int x0 = iCeil(_min(_min(ax, bx), cx)), x1 = iFloor(_max(_max(ax, bx), cx));
        int z0 = iCeil(_min(_min(az, bz), cz)), z1 = iFloor(_max(_max(az, bz), cz));
        clamp(x0, 0, dim - 1);
        clamp(x1, 0, dim - 1);
        clamp(z0, 0, dim - 1);
        clamp(z1, 0, dim - 1);

        bool stamped = false;
        for (int z = z0; z <= z1; ++z)
        {
            const float pz = float(z);
            for (int x = x0; x <= x1; ++x)
            {
                const float px = float(x);
                const float wa = (cx - bx) * (pz - bz) - (px - bx) * (cz - bz);
                const float wb = (ax - cx) * (pz - cz) - (px - cx) * (az - cz);
                const float wc = (bx - ax) * (pz - az) - (px - ax) * (bz - az);
                if (wa * area2 < 0.f || wb * area2 < 0.f || wc * area2 < 0.f)
                    continue;

                const float y = (wa * va.y + wb * vb.y + wc * vc.y) * inv_area;
                env::WaterMap::Texel& t = field[size_t(z) * dim + size_t(x)];
                if (!t.mask || y > t.surface)
                    t.surface = y;
                t.mask = 1;
                stamped = true;
                any = true;
            }
        }

        // A triangle narrower than a texel can miss every centre. Stamp the one its centroid
        // falls in so a thin stream still reads as water instead of as a chain of holes.
        if (!stamped)
        {
            const int mx = iFloor((ax + bx + cx) / 3.f + .5f);
            const int mz = iFloor((az + bz + cz) / 3.f + .5f);
            if (mx >= 0 && mx < dim && mz >= 0 && mz < dim)
            {
                const float y = _max(_max(va.y, vb.y), vc.y);
                env::WaterMap::Texel& t = field[size_t(mz) * dim + size_t(mx)];
                if (!t.mask || y > t.surface)
                    t.surface = y;
                t.mask = 1;
                any = true;
            }
        }
    }

    if (!any)
        return;

    // Bed, from the detail grid's 2 m heightmap where it reaches and from the containing body's
    // measured depth where it does not. Ground that decodes above the water is a bank caught
    // inside a water texel - it is clamped to the surface (zero depth) rather than rejected,
    // because falling back to the body depth there would dig a hole in the shallows.
    detail_heightmap details;
    details.open();

    // Terrain height everywhere, not only under water: the puddle fill needs the whole grid, and
    // reading it here means both maps stand on the same heights and the file is opened once.
    xr_vector<float> terrain;
    terrain.assign(size_t(dim) * size_t(dim), puddle_no_ground);

    const CVoxelTerrain& ground = voxel_terrain(*g_pGameLevel);
    xr_parallel_for("water: heights", TaskRange<size_t>(0, size_t(dim), 16), [&](const TaskRange<size_t>& rows) {
        for (size_t z = rows.begin(); z != rows.end(); ++z)
        {
            const float wz = bounds.vMin.z + (float(z) + .5f) * texel;
            for (int x = 0; x < dim; ++x)
            {
                const size_t at = z * dim + size_t(x);
                const float wx = bounds.vMin.x + (float(x) + .5f) * texel;

                // (A voxel terrain says its own height, finer than the grid's.)
                float base;
                const bool grounded = ground.Height(wx, wz, base) || details.base_at(wx, wz, base);
                if (grounded)
                    terrain[at] = base;

                env::WaterMap::Texel& t = field[at];
                if (!t.mask)
                    continue;

                if (grounded)
                    t.bed = _min(base, t.surface);
                else
                    t.bed = t.surface - water_body_depth_at(map.bodies, wx, wz);
            }
        }
    });
    details.close();

    // Water standing on a roof or a floor (a puddle on a flat roof, a flooded storey) has its bed there, not on the
    // terrain the detail grid knows under the building: taken as a pond fifteen metres deep, the winter's ice lifted
    // the ground's snow to its level along the walls (white sheets behind every window of Pripyat's blocks). Where
    // the grid makes the water deeper than a wader stands, the first solid face under the surface is its bed; a real
    // pond's ray meets its own bottom, the bed the grid gave. The ray starts over the surface (a roof's puddle lies a
    // centimetre over the roof) and passes the liquid faces.
    const LevelWater& bed_rules = *g_level_water;
    const float floor_ray = bed_rules.floor_from + bed_rules.floor_to;
    xr_parallel_for("water: beds", TaskRange<size_t>(0, size_t(dim)), [&](const TaskRange<size_t>& rows) {
        CDB::COLLIDER xrc;
        const Fvector down{ 0.f, -1.f, 0.f };
        for (size_t z = rows.begin(); z != rows.end(); ++z)
        {
            const float wz = bounds.vMin.z + (float(z) + .5f) * texel;
            for (int x = 0; x < dim; ++x)
            {
                env::WaterMap::Texel& t = field[z * dim + size_t(x)];
                if (!t.mask || t.surface - t.bed <= bed_rules.deep)
                    continue;
                const Fvector start{ bounds.vMin.x + (float(x) + .5f) * texel, t.surface + bed_rules.floor_from, wz };
                xrc.ray_query(0, model, start, down, t.surface - t.bed + floor_ray);
                float nearest = flt_max;
                for (size_t r = 0; r < xrc.r_count(); ++r)
                {
                    const CDB::RESULT& hit = xrc.r_begin()[r];
                    if (hit.range < nearest && !is_liquid(tris[hit.id]))
                        nearest = hit.range;
                }
                if (nearest < flt_max && start.y - nearest > t.bed + bed_rules.floor_above_bed)
                    t.bed = start.y - nearest;
            }
        }
    });

    bake_shore(field, texel);

    // The puddle fill, from the heights gathered above. One bake and one hand-over for both maps:
    // the renderer keys its upload on the field's identity, so a fill with a lifetime of its own
    // would sooner or later be a level behind the field it is read beside.
    xr_vector<float> fill;
    bake_puddle_fill(field, terrain, fill);

    // Running against standing water, for the ice of the season (water.ps, env::WaterMap::IceAt): every
    // connected sheet (8-connected, the surfaces of neighbours about level) is judged by its width - about
    // twice the distance to the bank deep inside it - against its area. A narrow channel many widths long
    // runs; it freezes later and keeps open lanes. A sheet inside a building (a
    // flooded cellar, a puddle on a factory floor: a roof over it and walls round it at most of its points)
    // never freezes - the ground keeps it above zero (env::WaterMap::class_indoor).
    // A solid hit within `range` along dir: passable faces (crowns, bushes, the water itself) are looked through.
    const LevelWaterKinds& kinds = *g_level_water_kinds;
    const auto solid_hit = [&space, &kinds](Fvector from, const Fvector& dir, float range) {
        collide::rq_result rq;
        for (int k = 0; k < kinds.looked_through && range > 0.01f; ++k)
        {
            if (!space.RayPick(from, dir, range, collide::rqtStatic, rq, nullptr))
                return false;
            const SGameMtl* m = GMLib.GetMaterialByIdx(u16(space.GetStaticTris()[rq.element].face.material));
            if (m && !m->Flags.test(SGameMtl::flPassable))
                return true;
            from.mad(dir, rq.range + 0.02f);
            range -= rq.range + 0.02f;
        }
        return false;
    };
    const auto enclosed = [&](const Fvector& p) {
        if (openness.Sky(p) > kinds.open_sky)
            return false;
        constexpr Fvector sides[4] = {{1.f, 0.f, 0.f}, {-1.f, 0.f, 0.f}, {0.f, 0.f, 1.f}, {0.f, 0.f, -1.f}};
        int walls = 0;
        for (const Fvector& d : sides)
            walls += solid_hit(p, d, kinds.wall_within) ? 1 : 0;
        return walls >= kinds.walls;
    };
    xr_vector<u8> flow(field.size(), 0);
    u32 indoor_sheets = 0;
    {
        xr_vector<u8> seen(field.size(), 0);
        xr_vector<size_t> stack, members;
        xr_vector<float> shores;
        for (size_t start = 0; start < field.size(); ++start)
        {
            if (!field[start].mask || seen[start])
                continue;
            members.clear();
            shores.clear();
            stack.clear();
            stack.push_back(start);
            seen[start] = 1;
            while (!stack.empty())
            {
                const size_t i = stack.back();
                stack.pop_back();
                members.push_back(i);
                shores.push_back(field[i].shore);
                const int x = int(i % size_t(dim)), z = int(i / size_t(dim));
                for (int dz = -1; dz <= 1; ++dz)
                    for (int dx = -1; dx <= 1; ++dx)
                    {
                        const int xx = x + dx, zz = z + dz;
                        if ((!dx && !dz) || xx < 0 || zz < 0 || xx >= dim || zz >= dim)
                            continue;
                        const size_t j = size_t(zz) * dim + size_t(xx);
                        if (field[j].mask && !seen[j] && _abs(field[j].surface - field[i].surface) < kinds.one_sheet)
                        {
                            seen[j] = 1;
                            stack.push_back(j);
                        }
                    }
            }
            const size_t k = std::min(shores.size() - 1, size_t(float(shores.size()) * kinds.width_at));
            std::nth_element(shores.begin(), shores.begin() + k, shores.end());
            const float width = std::max(kinds.width_of_it * shores[k], texel);
            const float area = float(members.size()) * texel * texel;
            if (width < kinds.running_width && area >= kinds.running_length * width * width)
                for (const size_t i : members)
                    flow[i] = env::WaterMap::class_running;
            // Indoors: some of its points, spread over it, a little over the surface.
            const size_t samples = std::min<size_t>(members.size(), kinds.indoor_points);
            u32 inside = 0;
            for (size_t s = 0; s < samples; ++s)
            {
                const size_t i = members[s * members.size() / samples];
                const int x = int(i % size_t(dim)), z = int(i / size_t(dim));
                const Fvector p{bounds.vMin.x + (float(x) + 0.5f) * texel, field[i].surface + kinds.indoor_height,
                    bounds.vMin.z + (float(z) + 0.5f) * texel};
                inside += enclosed(p) ? 1 : 0;
            }
            if (samples && float(inside) >= kinds.indoor_share * float(samples))
            {
                for (const size_t i : members)
                    flow[i] = env::WaterMap::class_indoor;
                ++indoor_sheets;
            }
        }
    }

    if (indoor_sheets)
        Msg("* [water] %u sheet(s) of water indoors: they never freeze", indoor_sheets);
    map.texels = std::move(field);
    map.fill = std::move(fill);
    map.flow = std::move(flow);
    map.bounds = bounds;
}

// Measures the level's water body once, from the static collision - the same liquid-material
// sweep qa_water_goto walks. The extent gives the sea-state solver its fetch, the mean depth
// gives the waves their shallow-water attenuation and the optics their path length. A level
// with no liquid triangle has no body, and costs nothing further.
void measure_water_body(CObjectSpace& space, const xr_vector<u8>& water, xr_vector<env::WaterBody>& bodies)
{
    CDB::MODEL* model = space.GetStaticModel();
    const CDB::TRI* tris = space.GetStaticTris();
    const Fvector* verts = space.GetStaticVerts();
    if (!model || !tris || !verts)
        return;
    const u32 count = model->get_tris_count();
    if (!count)
        return;

    const u32 stride = _max(1u, count / water_sweep_budget);

    Fbox extent;
    extent.invalidate();
    for (u32 i = 0; i < count; i += stride)
    {
        const CDB::TRI& tri = tris[i];
        if (!water[i])
            continue;
        for (int k = 0; k < 3; ++k)
            extent.modify(verts[tri.verts[k]]);
    }
    if (!extent.is_valid())
        return;

    // Second pass bins the liquid triangles into a coarse grid and keeps the topmost centroid of
    // each cell. Probing from a real centroid rather than from the cell's centre keeps every ray
    // starting under actual water - the extent of an L-shaped pond covers a lot of dry bank, and
    // banks would drag the mean depth to nothing. Two ponds at different heights each keep their
    // own surface this way as well.
    water_cell cells[water_grid * water_grid]{};
    const float span_x = _max(extent.vMax.x - extent.vMin.x, EPS_S);
    const float span_z = _max(extent.vMax.z - extent.vMin.z, EPS_S);
    for (u32 i = 0; i < count; i += stride)
    {
        const CDB::TRI& tri = tris[i];
        if (!water[i])
            continue;

        Fvector c;
        c.add(verts[tri.verts[0]], verts[tri.verts[1]]);
        c.add(verts[tri.verts[2]]);
        c.div(3.f);

        int cx = iFloor((c.x - extent.vMin.x) / span_x * water_grid);
        int cz = iFloor((c.z - extent.vMin.z) / span_z * water_grid);
        clamp(cx, 0, water_grid - 1);
        clamp(cz, 0, water_grid - 1);

        water_cell& cell = cells[cz * water_grid + cx];
        if (!cell.used || c.y > cell.top.y)
            cell.top = c;
        if (cell.used)
            cell.span.modify(Fvector2{c.x, c.z});
        else
            cell.span.set(c.x, c.z, c.x, c.z);
        cell.used = true;
        cell.body = -1;
    }

    // Split the occupied cells into connected sheets. A level is a kilometre across and almost
    // every one carries several disjoint bodies - a stream at one edge, a flooded pit at the
    // other - so one box around all of them would hand a two-metre pool the fetch and the depth
    // of a lake, and fetch is most of what decides how big the waves are. Plain 4-connected
    // flood fill over the grid, iterative so a long winding river cannot blow the stack.
    struct sheet
    {
        Fbox extent;
        double depth_sum;
        u32 probes;
        u32 cells;
    };
    xr_vector<sheet> sheets;
    xr_vector<int> stack;
    for (int start = 0; start < water_grid * water_grid; ++start)
    {
        if (!cells[start].used || cells[start].body >= 0)
            continue;

        const int id = int(sheets.size());
        sheets.emplace_back(sheet{});
        sheet& sh = sheets.back();
        sh.extent.invalidate();
        sh.depth_sum = 0.0;
        sh.probes = 0;
        sh.cells = 0;

        stack.clear();
        stack.push_back(start);
        cells[start].body = id;
        while (!stack.empty())
        {
            const int at = stack.back();
            stack.pop_back();
            water_cell& cell = cells[at];
            ++sh.cells;

            sh.extent.modify(Fvector{cell.span.min.x, cell.top.y, cell.span.min.y});
            sh.extent.modify(Fvector{cell.span.max.x, cell.top.y, cell.span.max.y});

            // One ray per cell, straight down from a real liquid centroid rather than from the
            // cell's centre: the extent of an L-shaped pond covers a lot of dry bank, and banks
            // would drag the mean depth to nothing.
            Fvector from = cell.top;
            from.y -= g_level_water->bed_from;
            collide::rq_result bed;
            if (space.RayPick(
                    from, Fvector{0.f, -1.f, 0.f}, g_level_water->bed_within, collide::rqtStatic, bed, nullptr))
            {
                // Another liquid surface below is not the bed either (stacked water, sheets
                // modelled two-sided).
                if (!(bed.element >= 0 && is_liquid(tris[bed.element])))
                {
                    sh.depth_sum += bed.range;
                    ++sh.probes;
                }
            }

            const int cx = at % water_grid;
            const int cz = at / water_grid;
            const int nb[4] = {cx > 0 ? at - 1 : -1, cx < water_grid - 1 ? at + 1 : -1,
                cz > 0 ? at - water_grid : -1, cz < water_grid - 1 ? at + water_grid : -1};
            for (const int n : nb)
            {
                if (n < 0 || !cells[n].used || cells[n].body >= 0)
                    continue;
                cells[n].body = id;
                stack.push_back(n);
            }
        }
    }
    if (sheets.empty())
        return;

    // Biggest first, then keep as many as the engine has room for. A level with a dozen puddles
    // loses the smallest of them to the pond-sized default, which is what they are anyway.
    std::sort(sheets.begin(), sheets.end(), [](const sheet& a, const sheet& b) { return a.cells > b.cells; });

    for (const sheet& sh : sheets)
    {
        if (bodies.size() >= env::WaterMap::max_bodies)
            break;
        if (sh.extent.is_valid())
            bodies.push_back({sh.extent, sh.probes ? float(sh.depth_sum / sh.probes) : env::WaterBody{}.depth});
    }
}
} // namespace

// Of a loading, beside its main line: it reads the collision, the level's files, the AI map and the trees' places, and
// nobody asks for what it makes before the player is there.
void da_bake_world_fields(CObjectSpace& space)
{
    CEnvironment& environment = env::services();
    environment.openness.Load(*space.GetStaticModel(), space.GetBoundingVolume());
    env::WaterMap map;
    // The liquid faces nothing draws are left out: no ponds of window frames and cellars.
    const xr_vector<u8> water = env::drawn_water(*space.GetStaticModel());
    measure_water_body(space, water, map.bodies);
    // Unconditionally, and not only where the sweep above found water. The field's water
    // channels come out empty on a dry level - which is correct, and every consumer gates on
    // coverage rather than on the map existing - but the puddle fill it bakes alongside them is
    // terrain concavity, and that is worth having on the levels that are nothing but terrain.
    bake_water_field(space, water, environment.openness.State(), map);
    environment.water.SetMap(std::move(map));
    // The season's snow: 1 m fields of ground, top and classes and this level's LUT, after the water it reads.
    da_snow_bake_level();
}

void CLevel::LoadObjects()
{
    string_path fn_game;

    if (!ai().get_alife() && ai().get_game_graph() && FS.exist(fn_game, "$level$", "level.game"))
    {
        IReader* stream = FS.r_open(fn_game);
        ai().patrol_path_storage_raw(*stream);
        FS.r_close(stream);
    }

    Objects.Load();
    bReady = true;
    IR_Capture();
    SetUpdates(true);
    SetDrawn(true);
}

void CLevel::LoadThings()
{
    game = xr_new<game_cl_GameState>();
    R_ASSERT(m_StaticParticles.empty());
    // loading static particles
    string_path fn_game;
    if (FS.exist(fn_game, "$level$", "level.ps_static"))
    {
        IReader* F = FS.r_open(fn_game);
        CParticlesObject* pStaticParticles;
        u32 chunk = 0;
        string256 ref_name;
        Fmatrix transform;
        Fvector zero_vel = {0.f, 0.f, 0.f};
        u32 ver = 0;
        for (IReader* OBJ = F->open_chunk_iterator(chunk); OBJ; OBJ = F->open_chunk_iterator(chunk, OBJ))
        {
            if (chunk == 0)
            {
                if (OBJ->length() == sizeof(u32))
                {
                    ver = OBJ->r_u32();
                    Msg("PS new version, %d", ver);
                    continue;
                }
            }
            const u16 gametype_usage = ver > 0 ? OBJ->r_u16() : 0;
            OBJ->r_stringZ(ref_name, sizeof(ref_name));
            OBJ->r(&transform, sizeof(Fmatrix));
            transform.c.y += g_level_particles->lift;

            if (ver == 0 || (gametype_usage & eGameIDSingle))
            {
                pStaticParticles = CParticlesObject::Create(ref_name, FALSE, false);
                pStaticParticles->UpdateParent(transform, zero_vel);
                pStaticParticles->Play(false);
                m_StaticParticles.push_back(pStaticParticles);
            }
        }
        FS.r_close(F);
    }

    // What the modules add to the level: effects, lights and models, beside the level's own.
    XMS::LevelThings things;
    XMS::ReadLevelThings(things);
    m_ModuleDress = xr_new<XmsLevelDress>();
    m_ModuleDress->Load(things);
    m_SmallAnimals = xr_make_unique<SmallAnimals>();
    m_scene_marks = xr_make_unique<SceneMarks>();
    LevelAir::set_perches(things.links);

    // loading static sounds
    VERIFY(m_level_sound_manager);
    m_level_sound_manager->Load();

    // loading sound environment: the level's own, with the boxes the modules add beside it
    {
        IReader* F = FS.exist(fn_game, "$level$", "level.snd_env") ? FS.r_open(fn_game) : nullptr;
        XMS::LevelThings things;
        XMS::ReadLevelThings(things);
        if (!things.sound_envs.empty())
            set_sound_environments(Sound, F, things.sound_envs);
        else if (F)
            Sound->set_geometry_env(F);
        if (F)
            FS.r_close(F);
    }
    // loading SOM
    if (FS.exist(fn_game, "$level$", "level.som"))
    {
        IReader* F = FS.r_open(fn_game);
        Sound->set_geometry_som(F);
        FS.r_close(F);
    }

    // loading random (around player) sounds
    if (pSettings->section_exist("sounds_random"))
    {
        CInifile::Sect& S = pSettings->r_section("sounds_random");
        Sounds_Random.reserve(S.Data.size());
        for (const auto& I : S.Data)
        {
            Sounds_Random.emplace_back().create(I.first.c_str(), st_Effect, sg_SourceType);
        }
        Sounds_Random_dwNextTime = Device.TimerAsync() + g_random_sounds->first_after;
        Sounds_Random_Enabled = FALSE;
    }

    if (g_pGamePersistent->pEnvironment && env::services().eff_Rain)
        env::services().eff_Rain->InvalidateState();

    // loading scripts
    auto& scriptEngine = *GEnv.ScriptEngine;
    scriptEngine.remove_script_process(ScriptProcessor::Level);
    shared_str scripts;
    if (pLevel->section_exist("level_scripts") && pLevel->line_exist("level_scripts", "script"))
        scripts = pLevel->r_string("level_scripts", "script");
    else
        scripts = "";
    scriptEngine.add_script_process(ScriptProcessor::Level, scriptEngine.CreateScriptProcess("level", scripts));

    env::services().weather.SetClock(GetEnvironmentGameDayTimeSec(), GetEnvironmentTimeFactor());
}

namespace
{
// What the triangles say of their material - the number and the flags beside it, the word without the sector - by the
// number the level's file has for it.
class MaterialTable
{
    static constexpr u32 unknown = u32(-1);
    xr_vector<u32> words = xr_vector<u32>(size_t(1) << 14, unknown);

public:
    void add(u32 number, u16 index, const SGameMtl& material)
    {
        if (number >= words.size() || words[number] != unknown)
            return;
        CDB::TRI word{};
        word.face.material = index;
        word.face.suppress_shadows = material.Flags.is(SGameMtl::flSuppressShadows);
        word.face.suppress_wm = material.Flags.is(SGameMtl::flSuppressWallmarks);
        words[number] = word.dummy;
    }

    void apply(CDB::TRI* tris, u32 count) const
    {
        for (CDB::TRI& tri : std::span{tris, count})
        {
            const u32 word = words[tri.face.material];
            if (word == unknown)
                xrDebug::Fatal(DEBUG_INFO, "Game material '%d' not found", tri.face.material);
            const u32 sector = tri.face.sector;
            tri.dummy = word;
            tri.face.sector = sector;
        }
    }
};
} // namespace

void CLevel::Load_GameSpecific_CFORM(CDB::TRI* tris, u32 count) { RemapCFORMMaterials(tris, count); }

void CLevel::RemapCFORMMaterials(CDB::TRI* tris, u32 count)
{
    MaterialTable table;
    u16 index = 0;
    for (auto I = GMLib.FirstMaterial(); I != GMLib.LastMaterial(); ++I, ++index)
        if (!(*I)->Flags.test(SGameMtl::flDynamic))
            table.add(u32((*I)->GetID()), index, **I);
    table.apply(tris, count);
}

void CLevel::Load_GameSpecific_CFORM_SetMaterials(CDB::TRI* tris, u32 count, xr_map<u16, shared_str>& gameMtls)
{
    SetCFORMMaterials(tris, count, gameMtls);
}

void CLevel::SetCFORMMaterials(CDB::TRI* tris, u32 count, xr_map<u16, shared_str>& gameMtls)
{
    // SkyLoader: reassing material indexes because they could have changed after various gamemtl.xr edits
    MaterialTable table;
    for (const auto& [number, name] : gameMtls)
    {
        const SGameMtl* material = GMLib.GetMaterial(name.c_str());
        R_ASSERT2(material, make_string("Game material '%s' not found", name.c_str()).c_str());
        table.add(number, GMLib.GetMaterialIdx(name.c_str()), *material);
    }
    table.apply(tris, count);
}
