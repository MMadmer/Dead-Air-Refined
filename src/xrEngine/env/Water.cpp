// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "env/Water.h"

#include "IGame_Level.h"
#include "da_ice.h"
#include "da_particle_suppress.h"
#include "da_snow_field.h"
#include "env/EnvironmentFrame.h"
#include "xrCore/Math/LatticeNoise.h"
#include "xrCore/Tuning.h"
#include "xrMaterialSystem/GameMtlLib.h"

// The lattice hash of the puddles' noise, one text for the shaders and for the engine.
#include "../../../packaging/dead-air-x64/compatibility/gamedata/shaders/r3/da_lattice.h"

// The preset's: how many waves the surface may evaluate, the texels of the ripple simulation as its targets were made (0
// without them), whether the puddles go by the fill map.
extern int ps_r__water_waves;
extern int ps_r__water_ripple_active;
extern int ps_r__puddle_fill;

namespace env
{
namespace
{
// The open water a material may say, metres: here and in a dead_air_x64_water.ltx.
constexpr Fvector2 fetch_bounds{5.f, 500.f};

void read_material(const Tuning::Section& in, WaterProfile& to)
{
    in(to.sigma_t, "sigma_t");
    in(to.body_r, "body_r");
    in(to.scum, "scum", 0.f, 1.f);
    in(to.fetch_max, "fetch_max", fetch_bounds.x, fetch_bounds.y);
    in(to.wave_damp, "wave_damp", 0.f, 1.f);
}

struct WaterMaterials
{
    float unmeasured_depth;
    Fvector2 depth;
    std::array<shared_str, 2> unspoken;
    WaterProfile before_level;
    xr_vector<std::pair<xr_string, WaterProfile>> known;
    void Read(const Tuning::Section& in)
    {
        in(unmeasured_depth, "unmeasured_depth");
        in(depth, "depth", 0.001f, 1000.f);
        in(unspoken, "unspoken");
        read_material(in.beside("engine_water_before_level"), before_level);
        constexpr pcstr beginning = "engine_water_material_";
        in.each_beside(beginning, [&](const Tuning::Section& one)
        {
            auto& [name, material] = known.emplace_back();
            name = one.name().c_str() + xr_strlen(beginning);
            read_material(one, material);
        });
    }
};
const Tuning::Table<WaterMaterials> g_water{"engine_water"};

struct WaterColumn
{
    float lift, reach, flush, remembered;
    void Read(const Tuning::Section& in)
    {
        in(lift, "lift");
        in(reach, "reach");
        in(flush, "flush");
        in(remembered, "remembered");
    }
};
const Tuning::Table<WaterColumn> g_water_column{"engine_water_column"};

struct WaterImpacts
{
    float same_within, same_place, plainly_seen, blast_radius, blast_speed, speed, fades, thins, gone;
    float dimple, dimple_blast_over, dimple_blast;
    Fvector2 dimple_size;
    void Read(const Tuning::Section& in)
    {
        in(same_within, "same_within");
        in(same_place, "same_place");
        in(plainly_seen, "plainly_seen");
        in(blast_radius, "blast_radius");
        in(blast_speed, "blast_speed");
        in(speed, "speed");
        in(fades, "fades", 0.001f);
        in(thins, "thins", 0.f);
        in(gone, "gone");
        in(dimple, "dimple");
        in(dimple_blast_over, "dimple_blast_over");
        in(dimple_blast, "dimple_blast");
        in(dimple_size, "dimple_size", 0.001f, 100.f);
    }
};
const Tuning::Table<WaterImpacts> g_water_impacts{"engine_water_impacts"};

struct WaterDrains
{
    float dry, fills_in, rain_from, fills_by_least_rain, fills_by_rain;
    void Read(const Tuning::Section& in)
    {
        in(dry, "dry");
        in(fills_in, "fills_in", 0.001f);
        in(rain_from, "rain_from");
        in(fills_by_least_rain, "fills_by_least_rain");
        in(fills_by_rain, "fills_by_rain");
    }
};
const Tuning::Table<WaterDrains> g_water_drains{"engine_water_drains"};

struct WaterWakes
{
    float narrowest, held, fades;
    void Read(const Tuning::Section& in)
    {
        in(narrowest, "narrowest", 0.001f);
        in(held, "held");
        in(fades, "fades", 0.001f);
    }
};
const Tuning::Table<WaterWakes> g_water_wakes{"engine_water_wakes"};

struct WaterRipples
{
    float size, speed;
    void Read(const Tuning::Section& in)
    {
        in(size, "size", 2.f * WaterFrame::ripple_edge, 1024.f);
        in(speed, "speed");
    }
};
const Tuning::Table<WaterRipples> g_water_ripples{"engine_water_ripples"};

struct WaterSea
{
    float inertia, fetch_without_water, least_fetch, least_height, least_length;
    float redrawn_by_wind, redrawn_least_wind, redrawn_by_turn;
    void Read(const Tuning::Section& in)
    {
        in(inertia, "inertia", 0.001f);
        in(fetch_without_water, "fetch_without_water");
        in(least_fetch, "least_fetch", 0.001f);
        in(least_height, "least_height", 0.f);
        in(least_length, "least_length", 0.001f);
        in(redrawn_by_wind, "redrawn_by_wind");
        in(redrawn_least_wind, "redrawn_least_wind");
        in(redrawn_by_turn, "redrawn_by_turn");
    }
};
const Tuning::Table<WaterSea> g_water_sea{"engine_water_sea"};

struct WaterWaves
{
    float shortest, next, share, steepest, spread, spread_by_band;
    std::array<float, 8> across;
    void Read(const Tuning::Section& in)
    {
        in(shortest, "shortest", 0.001f);
        in(next, "next", 0.01f, 1.f);
        in(share, "share", 0.f);
        in(steepest, "steepest", 0.f);
        in(across, "across");
        in(spread, "spread");
        in(spread_by_band, "spread_by_band");
    }
};
const Tuning::Table<WaterWaves> g_water_waves{"engine_water_waves"};

// A key of the ice under this is none.
constexpr float ice_least = 0.02f;

float wrap_pi(float a)
{
    a = fmodf(a + PI, PI_MUL_2);
    return (a < 0.f ? a + PI_MUL_2 : a) - PI;
}

} // namespace

float UnmeasuredDepth() { return g_water->unmeasured_depth; }

namespace water_law
{
// Without the swell their ocean had: under half a metre a second the wind raises no capillary at all and a pond is a mirror.
float mean_square_slope(float wind)
{
    const float u = std::max(wind - 0.5f, 0.f);
    return 1e-4f + (0.003f + 5.12e-3f * u) * std::min(u, 1.f);
}

float puddle_noise(float px, float py)
{
    const float ix = floorf(px), iy = floorf(py);
    float fx = px - ix, fy = py - iy;
    fx = fx * fx * (3.f - 2.f * fx);
    fy = fy * fy * (3.f - 2.f * fy);
    const float a = da_lattice_hash(ix, iy, 0u);
    const float b = da_lattice_hash(ix + 1.f, iy, 0u);
    const float c = da_lattice_hash(ix, iy + 1.f, 0u);
    const float d = da_lattice_hash(ix + 1.f, iy + 1.f, 0u);
    return (a * (1.f - fx) + b * fx) * (1.f - fy) + (c * (1.f - fx) + d * fx) * fy;
}

float puddle_relief(float x, float z)
{
    return puddle_noise(x * 0.33f, z * 0.33f) * 0.62f + puddle_noise(x * 1.10f, z * 1.10f) * 0.38f;
}

float puddle_slope(float ground_ny) { return clampr((_abs(ground_ny) - 0.62f) * 2.2f, 0.f, 1.f); }

float puddle_share(float relief, float standing, float size)
{
    const float threshold = 0.86f + (0.30f - 0.86f) * clampr(size, 0.f, 1.f) + (1.f - standing) * 0.15f;
    const float s = clampr((relief - threshold) / 0.10f, 0.f, 1.f);
    return s * s * (3.f - 2.f * s) * standing;
}

// In lobes of 20 m.
float ice_noise(float x, float z)
{
    return lattice::value_noise(
        x * 0.05f, z * 0.05f, [](int cx, int cz) { return float(lattice::bits(cx, cz)) * (1.f / 16777216.f); });
}

float ice_cover(const Fvector4& keys, float noise, bool on_map, bool runs, float shore)
{
    // Water the map does not carry - a passable sheet that is no liquid - stands, and is patchy while the key is partial.
    if (!on_map)
        return keys.x < ice_least ? 0.f : clampr((keys.x * 1.2f - noise) * 5.f, 0.f, 1.f);
    // It grows out from the banks: the front stands key * reach metres from the nearest one, ragged by the noise, and
    // closes over at a key of 1.
    const float key = runs ? keys.y : keys.x;
    if (key < ice_least)
        return 0.f;
    const float reach = key * (runs ? 40.f : 38.f);
    return clampr((reach - shore + 3.f * (noise * 2.f - 1.f)) * 0.5f, 0.f, 1.f);
}
} // namespace water_law

//--------------------------------------------------------------------------------------------------------------------
// The level's water
//--------------------------------------------------------------------------------------------------------------------
int WaterMap::TexelAt(const Fvector& p) const
{
    if (texels.empty())
        return -1;
    const float u = (p.x - bounds.vMin.x) * inv_extent.x;
    const float v = (p.z - bounds.vMin.z) * inv_extent.y;
    if (u < 0.f || u >= 1.f || v < 0.f || v >= 1.f)
        return -1;
    const int x = clampr(int(u * float(dim)), 0, dim - 1);
    const int z = clampr(int(v * float(dim)), 0, dim - 1);
    return z * dim + x;
}

bool WaterMap::At(const Fvector& p, float& surface, float& bed) const
{
    const int at = TexelAt(p);
    if (at < 0 || !texels[at].mask)
        return false;
    surface = texels[at].surface;
    bed = texels[at].bed;
    return true;
}

float WaterMap::SurfaceAt(const Fvector& p) const
{
    float surface, bed;
    return At(p, surface, bed) ? surface : -flt_max;
}

float WaterMap::ShoreDistance(const Fvector& p) const
{
    const int at = TexelAt(p);
    return at < 0 ? -flt_max : texels[at].shore;
}

bool WaterMap::FlowingAt(const Fvector& p) const
{
    const int at = TexelAt(p);
    return at >= 0 && flow[at] == class_running;
}

float WaterMap::FillAt(const Fvector& p) const
{
    if (fill.empty())
        return 0.f;
    const float u = (p.x - bounds.vMin.x) * inv_extent.x;
    const float v = (p.z - bounds.vMin.z) * inv_extent.y;
    if (u < 0.f || u > 1.f || v < 0.f || v > 1.f)
        return 0.f;

    const float fx = u * float(dim) - .5f;
    const float fz = v * float(dim) - .5f;
    const int bx = iFloor(fx), bz = iFloor(fz);
    const float tx = fx - float(bx), tz = fz - float(bz);
    const int x0 = clampr(bx, 0, dim - 1), x1 = clampr(bx + 1, 0, dim - 1);
    const int z0 = clampr(bz, 0, dim - 1), z1 = clampr(bz + 1, 0, dim - 1);
    const float top = fill[size_t(z0) * dim + size_t(x0)] * (1.f - tx) + fill[size_t(z0) * dim + size_t(x1)] * tx;
    const float bot = fill[size_t(z1) * dim + size_t(x0)] * (1.f - tx) + fill[size_t(z1) * dim + size_t(x1)] * tx;
    return top + (bot - top) * tz;
}

float WaterMap::IceAt(const Fvector& p) const
{
    // A hole broken into it is open water (da_ice.h).
    if (da_ice_in_hole(p))
        return 0.f;
    // The keys of standing and of running water, which freezes later and keeps a lane over its current.
    const Fvector4& keys = da_snow_frame().ice;
    if (std::max(keys.x, keys.y) < ice_least)
        return 0.f;
    const float noise = water_law::ice_noise(p.x, p.z);
    const int at = TexelAt(p);
    if (at < 0 || !texels[at].mask)
        return water_law::ice_cover(keys, noise, false, false, 0.f);
    return flow[at] == class_indoor ? 0.f : water_law::ice_cover(keys, noise, true, flow[at] == class_running, texels[at].shore);
}

bool WaterMap::ColumnAt(const Fvector& p, float& surface, float& bed, WaterProbe* memo) const
{
    float sheet;
    if (!At(p, sheet, bed) || p.y >= sheet)
        return false;
    surface = sheet;

    const WaterColumn& column = *g_water_column;
    const float near_by = column.remembered;
    if (memo && memo->valid && _abs(p.x - memo->at.x) < near_by && _abs(p.z - memo->at.z) < near_by &&
        _abs(p.y - memo->at.y) < near_by)
    {
        if (!memo->open)
            return false;
        surface = memo->surface;
        return p.y < surface;
    }
    if (!g_pWorld)
        return false;

    const float depth = sheet - p.y;
    const float lift = _min(column.lift, 0.5f * depth); // a point just under the surface starts below it too
    Fvector start = p;
    start.y += lift;

    // Every face on the way, of both windings: a ceiling faces down at the ray, a floor above it away, and the sheet of
    // the water is seen from below.
    CObjectSpace& space = g_pWorld->ObjectSpace;
    static thread_local CDB::COLLIDER collider;
    collider.ray_query(0, space.GetStaticModel(), start, {0.f, 1.f, 0.f}, depth - lift + column.reach);

    const CDB::TRI* tris = space.GetStaticTris();
    float liquid = flt_max, solid = flt_max;
    const size_t materials = GMLib.CountMaterial();
    for (const CDB::RESULT& r : *collider.r_get())
    {
        const u16 idx = u16(tris[r.id].face.material);
        const SGameMtl* m = idx < materials ? GMLib.GetMaterialByIdx(idx) : nullptr;
        if (m && m->Flags.test(SGameMtl::flLiquid))
            liquid = _min(liquid, r.range);
        else if (!m || !m->Flags.test(SGameMtl::flPassable)) // foliage and fake volumes hold no water
            solid = _min(solid, r.range);
    }
    // No sheet at all over this very spot is a texel only partly wet; a solid face first is a roof, a floor or the ground
    // under a sheet that belongs somewhere else.
    const bool open = liquid < flt_max && liquid <= solid + column.flush;
    if (open)
        surface = start.y + liquid;
    if (memo)
        *memo = {p, surface, open, true};
    return open && p.y < surface;
}

float WaterFrame::PuddleAt(const Fvector& pos, float ground_ny, float standing) const
{
    if (standing < 0.01f || puddle_size < 0.005f)
        return 0.f;
    const float slope = water_law::puddle_slope(ground_ny);
    if (slope < 0.01f)
        return 0.f;
    if (float surface, bed; map->At(pos, surface, bed) && surface > pos.y + water_law::puddle_submerged)
        return 0.f;
    float n = water_law::puddle_relief(pos.x, pos.z);
    if (ps_r__puddle_fill > 0)
        n = clampr(n + map->FillAt(pos) * water_law::puddle_fill_gain, 0.f, 1.f);
    return water_law::puddle_share(n, standing, puddle_size) * slope;
}

//--------------------------------------------------------------------------------------------------------------------
// The service
//--------------------------------------------------------------------------------------------------------------------
WaterFrame StillWater()
{
    WaterFrame still;
    still.ripple_speed = g_water_ripples->speed;
    for (WaterProfile& material : still.profile)
        material = g_water->before_level;
    return still;
}

Water::Water()
{
    m_now = StillWater();
    m_now.map = &m_map;
    Reset();
}

void Water::Reset()
{
    // (Seventeen megabytes of the level that is left go with it.)
    m_map = {};
    m_eye = {};
    m_depth = UnmeasuredDepth();
    m_seed_wind = -1.f;
    for (Wader& w : m_wakes)
        w.used = false;
    for (Fmatrix& rows : m_now.wave)
        memset(&rows, 0, sizeof(rows));
    m_now.body.set(m_depth, g_water_sea->fetch_without_water, 0.f, 0.f);
    PackWakes();
    m_now.ripple_window.set(0.f, 0.f, 0.f, 0.f);
    m_now.eye_depth = 0.f;
    m_now.eye_surface = 0.f;
}

void Water::SetMap(WaterMap&& map)
{
    static u32 revision = 0;
    m_map = std::move(map);
    constexpr size_t need = size_t(WaterMap::dim) * WaterMap::dim;
    if (m_map.texels.size() == need && m_map.bounds.is_valid())
    {
        const float ex = std::max(m_map.bounds.vMax.x - m_map.bounds.vMin.x, EPS_S);
        const float ez = std::max(m_map.bounds.vMax.z - m_map.bounds.vMin.z, EPS_S);
        m_map.inv_extent.set(1.f / ex, 1.f / ez);
        m_map.texel = ex / float(WaterMap::dim);
        m_map.revision = ++revision;
        if (m_map.fill.size() != need)
            m_map.fill.assign(need, 0.f);
        if (m_map.flow.size() != need)
            m_map.flow.assign(need, 0);
    }
    else
    {
        m_map.texels.clear();
        m_map.fill.clear();
        m_map.flow.clear();
        m_map.revision = 0;
    }
    for (WaterBody& body : m_map.bodies)
        clamp(body.depth, g_water->depth.x, g_water->depth.y);
    // The fetch and the depth are another level's.
    m_eye = {};
    m_seed_wind = -1.f;
}

void Water::LoadProfiles(const shared_str& level)
{
    string_path path;
    FS.update_path(path, "$game_config$", "dead_air_x64_water.ltx");
    ReadProfiles(CInifile(path, true), level);
}

// The materials are data: the file maps a level to two names, and the names to their numbers. Each thing it lacks - itself,
// the level, a section, a key - falls back one step, down to [engine_water_material_<name>].
void Water::ReadProfiles(const CInifile& ini, const shared_str& level)
{
    const auto by_name = [](pcstr name, WaterProfile& out)
    {
        for (const auto& [known, material] : g_water->known)
            if (known == name)
                out = material;
    };
    const std::array<shared_str, 2>& fallback = g_water->unspoken;
    for (int slot = 0; slot < 2; ++slot)
        by_name(fallback[slot].c_str(), m_now.profile[slot]);

    // The flat sprite rings of the stock hits on water give way to the ripples (da_particle_suppress.h).
    da_particle_suppress_set(
        ini.line_exist("water_impact", "suppress_effects") ? ini.r_string("water_impact", "suppress_effects") : nullptr);

    pcstr names = nullptr;
    if (ini.section_exist("water_levels"))
    {
        if (level.size() && ini.line_exist("water_levels", level.c_str()))
            names = ini.r_string("water_levels", level.c_str());
        else if (ini.line_exist("water_levels", "default"))
            names = ini.r_string("water_levels", "default");
    }

    for (int slot = 0; slot < 2; ++slot)
    {
        string64 name;
        if (names && slot < _GetItemCount(names))
            _GetItem(names, slot, name);
        else
            xr_strcpy(name, fallback[slot].c_str());
        WaterProfile& p = m_now.profile[slot];
        by_name(name, p);

        string128 section;
        strconcat(sizeof(section), section, "water_profile_", name);
        if (!ini.section_exist(section))
            continue;
        // (A negative extinction would grow without bound along the ray.)
        if (ini.line_exist(section, "sigma_t"))
        {
            const Fvector3 v = ini.r_fvector3(section, "sigma_t");
            p.sigma_t.set(std::max(v.x, 0.f), std::max(v.y, 0.f), std::max(v.z, 0.f));
        }
        if (ini.line_exist(section, "body_r"))
        {
            const Fvector3 v = ini.r_fvector3(section, "body_r");
            p.body_r.set(clampr(v.x, 0.f, 1.f), clampr(v.y, 0.f, 1.f), clampr(v.z, 0.f, 1.f));
        }
        if (ini.line_exist(section, "scum"))
            p.scum = clampr(ini.r_float(section, "scum"), 0.f, 1.f);
        if (ini.line_exist(section, "fetch_max"))
            p.fetch_max = clampr(ini.r_float(section, "fetch_max"), fetch_bounds.x, fetch_bounds.y);
        if (ini.line_exist(section, "wave_damp"))
            p.wave_damp = clampr(ini.r_float(section, "wave_damp"), 0.f, 1.f);
    }
}

void Water::Update(const WindFrame& wind, float rain_density, float delta)
{
    PackHits(clampr(rain_density, 0.f, 1.f));
    PackWakes();
    Sea(wind, delta);
    Eye();
    const Feedback& drawn = feedback();
    m_now.puddle_size = drawn.puddle_size.load(std::memory_order_relaxed);
}

//--------------------------------------------------------------------------------------------------------------------
// The impacts and the wakes
//--------------------------------------------------------------------------------------------------------------------
void Water::Hit(const Fvector& pos, float radius, bool drain)
{
    const WaterImpacts& law = *g_water_impacts;
    // A body that slides into the water touches it every step of the physics: one ring in so long for a spot.
    if (!drain)
        for (const Impact& h : m_hits)
            if (h.used && !h.drain && Device.fTimeGlobal - h.birth < law.same_within && h.pos.distance_to_sqr(pos) < _sqr(law.same_place))
                return;

    // Without a free one the ring the eye sees least gives way - unless it is plainly seen itself: a ninth ring is not
    // missed, one that vanishes as it spreads is. A drain takes the oldest of all then; a ring never takes a drain's.
    Impact* slot = nullptr;
    for (Impact& h : m_hits)
        if (!h.used)
        {
            slot = &h;
            break;
        }
    if (!slot)
    {
        for (Impact& h : m_hits)
            if (!h.drain && (!slot || h.amplitude < slot->amplitude))
                slot = &h;
        if (slot && slot->amplitude > law.plainly_seen)
            slot = nullptr;
    }
    if (!slot && drain)
        for (Impact& h : m_hits)
            if (!slot || h.birth < slot->birth)
                slot = &h;
    if (!slot)
        return;

    slot->used = true;
    slot->drain = drain;
    slot->pos = pos;
    slot->radius = radius;
    slot->birth = Device.fTimeGlobal;
    slot->amplitude = 1.f;
    // A ring born inside the window is the simulation's: it digs the cavity of the hit and carries the wave, and the
    // drawn ring only goes on past the window's edge. One born outside is drawn everywhere. The cavity decides the
    // lengths of the waves, and that of a blast grows faster.
    slot->crater = 0.f;
    const Fvector4& window = m_now.ripple_window;
    if (!drain && window.z > 0.f)
    {
        const float half = window.z * 0.5f - WaterFrame::ripple_edge;
        if (_abs(pos.x - window.x) < half && _abs(pos.z - window.y) < half)
            slot->crater = clampr(law.dimple * radius + law.dimple_blast * std::max(radius - law.dimple_blast_over, 0.f),
                law.dimple_size.x, law.dimple_size.y);
    }

    if (ps_e_wind_dbg)
        Msg("* [water] %s r=%.1f at (%.0f, %.0f, %.0f)", drain ? "drain" : "ring", radius, pos.x, pos.y, pos.z);
}

void Water::PackHits(float rain_density)
{
    const WaterImpacts& law = *g_water_impacts;
    const WaterDrains& drained = *g_water_drains;
    u32 row = 0;
    for (Impact& h : m_hits)
    {
        float amp = 0.f, ring = 0.f;
        const float age = Device.fTimeGlobal - h.birth;
        if (h.used && !h.drain)
        {
            // A ring thins as it grows, about by 1/r, and lives until it cannot be seen. One the field carries runs at the
            // field's speed, so the two are one front where the window ends.
            ring = (h.crater > 0.f ? m_now.ripple_speed : (h.radius > law.blast_radius ? law.blast_speed : law.speed)) * age;
            amp = expf(-age / law.fades) / (1.f + ring * law.thins);
        }
        else if (h.used)
        {
            // The ground stays dry for a while, then the water seeps back, sooner in the rain.
            const float rate = rain_density > drained.rain_from ?
                (drained.fills_by_least_rain + drained.fills_by_rain * rain_density) :
                (1.f / drained.fills_in);
            amp = age <= drained.dry ? 1.f : 1.f - (age - drained.dry) * rate;
        }
        h.amplitude = amp;
        if (h.used && amp < law.gone)
            h.used = false;
        if (!h.used)
            continue;

        float* pos = m_now.hit_pos[row / 4][row % 4];
        float* par = m_now.hit_par[row / 4][row % 4];
        ++row;
        pos[0] = h.pos.x;
        pos[1] = h.pos.y;
        pos[2] = h.pos.z;
        pos[3] = h.radius;
        par[0] = amp;
        par[1] = ring;
        par[2] = h.drain ? 1.f : 0.f;
        par[3] = h.crater;
    }
    m_now.hits = row;
    for (; row < WaterFrame::max_hits; ++row)
    {
        m_now.hit_pos[row / 4][row % 4][3] = 0.f;
        m_now.hit_par[row / 4][row % 4][0] = 0.f;
    }
}

void Water::Wake(const Fvector& pos, float radius, float strength, const Fvector2& velocity, u32 id)
{
    // The foot's own by its id - two feet pass within a hand of each other every stride -, else a free one, else the
    // faintest.
    Wader* slot = nullptr;
    for (Wader& w : m_wakes)
        if (w.used && w.id == id)
        {
            slot = &w;
            break;
        }
    if (!slot)
        for (Wader& w : m_wakes)
            if (!w.used)
            {
                slot = &w;
                break;
            }
    if (!slot)
        for (Wader& w : m_wakes)
            if (!slot || w.strength < slot->strength)
                slot = &w;
    *slot = {pos, std::max(radius, g_water_wakes->narrowest), strength, velocity, Device.fTimeGlobal, id, true};
}

void Water::PackWakes()
{
    const WaterWakes& law = *g_water_wakes;
    u32 row = 0;
    for (Wader& w : m_wakes)
    {
        if (!w.used)
            continue;
        // At full strength while the foot is said; the hold bridges a frame or two.
        const float fade = 1.f - clampr((Device.fTimeGlobal - w.touched - law.held) / law.fades, 0.f, 1.f);
        if (fade <= 0.f)
        {
            w.used = false;
            continue;
        }
        float* pos = m_now.wake_pos[row / 4][row % 4];
        float* par = m_now.wake_par[row / 4][row % 4];
        ++row;
        pos[0] = w.pos.x;
        pos[1] = w.pos.y;
        pos[2] = w.pos.z;
        pos[3] = w.radius;
        par[0] = w.strength * fade;
        par[1] = w.velocity.x;
        par[2] = w.velocity.y;
        par[3] = 0.f;
    }
    m_now.wakes = row;
    for (; row < WaterFrame::max_wakes; ++row)
    {
        m_now.wake_pos[row / 4][row % 4][3] = 0.f;
        m_now.wake_par[row / 4][row % 4][0] = 0.f;
    }
}

//--------------------------------------------------------------------------------------------------------------------
// The sea
//--------------------------------------------------------------------------------------------------------------------
void Water::Sea(const WindFrame& wind, float delta)
{
    const WaterSea& law = *g_water_sea;
    // A sea has inertia: it tells a wind that has picked up from a gust that went through. A wind that stands still raises
    // nothing.
    if (wind.time < m_wind_time)
        m_wind = -1.f;
    m_wind_time = wind.time;
    const float u10 = std::max(wind.SpeedMs(), 0.f);
    if (m_wind < 0.f)
        m_wind = u10;
    else
        m_wind += (u10 - m_wind) * (1.f - expf(-(wind.frozen ? 0.f : delta) / law.inertia));
    const float U = std::max(m_wind, 0.f);

    // The fetch: the body nearest to the eye along the wind. A pond long from east to west is choppier in an easterly.
    float fetch = law.fetch_without_water;
    if (m_map.HasWater())
    {
        const Fvector& eye = Device.vCameraPosition;
        const WaterBody* best = nullptr;
        float best_d = flt_max;
        for (const WaterBody& body : m_map.bodies)
        {
            const float ddx = eye.x - clampr(eye.x, body.extent.vMin.x, body.extent.vMax.x);
            const float ddz = eye.z - clampr(eye.z, body.extent.vMin.z, body.extent.vMax.z);
            const float d = ddx * ddx + ddz * ddz;
            if (d < best_d)
            {
                best_d = d;
                best = &body;
            }
        }
        if (best)
        {
            const Fbox& e = best->extent;
            m_depth = best->depth;
            fetch = (e.vMax.x - e.vMin.x) * _abs(_sin(wind.dir)) + (e.vMax.z - e.vMin.z) * _abs(_cos(wind.dir));
        }
    }
    const WaterProfile& material = m_now.profile[0];
    const float X = clampr(fetch, law.least_fetch, std::max(material.fetch_max, law.least_fetch));
    const float damp = clampr(material.wave_damp, 0.f, 1.f);

    // The growth of a sea by its fetch (JONSWAP): everything is a product of the friction velocity, so a calm is a zero,
    // and the floors keep the lengths positive.
    constexpr float cbrt_g = 2.140703f; // cbrt(9.81)
    const float drag = 0.001f * (1.1f + 0.035f * U);
    const float friction = U * _sqrt(drag);
    const float height = std::max(0.0413f * friction * _sqrt(X / 9.81f), law.least_height) * damp;
    const float wavelength = std::max(0.0898f * powf(X * friction, 2.f / 3.f) / cbrt_g, law.least_length);
    const float slope = water_law::mean_square_slope(U) * damp;

    // The shader's heading is (cos, sin) in the world's XZ, the wind's (sin, cos). Drawn again only when the weather has
    // moved, not a gust: every new wavenumber shifts the crests.
    const float heading = PI_DIV_2 - wind.dir;
    if (m_seed_wind < 0.f || _abs(U - m_seed_wind) > law.redrawn_by_wind * std::max(m_seed_wind, law.redrawn_least_wind) ||
        _abs(wrap_pi(heading - m_seed_heading)) > deg2rad(law.redrawn_by_turn))
    {
        m_seed_wind = U;
        m_seed_heading = heading;
        Seed(heading, wavelength, slope, wind.time);
    }

    m_now.sea.set(height, wavelength, slope, U);
    m_now.body.set(m_depth, X, 0.f, m_now.body.w);

    // The window of the ripples, on whole texels: one that slides smears what it resamples. By the targets as they were
    // made, not by the preset's wish.
    const Fvector& eye = Device.vCameraPosition;
    if (const int texels = ps_r__water_ripple_active; texels > 0)
    {
        const float size = g_water_ripples->size;
        const float texel = size / float(texels);
        m_now.ripple_window.set(
            floorf(eye.x / texel + 0.5f) * texel, floorf(eye.z / texel + 0.5f) * texel, size, 1.f / float(texels));
        m_now.ripple_speed = g_water_ripples->speed;
    }
    else
    {
        m_now.ripple_window.set(0.f, 0.f, 0.f, 0.f);
        m_now.ripple_speed = g_water_impacts->speed;
    }
}

// The waves are drawn out of the slope, not out of the height: the surface is a normal and never geometry, and the mean
// square slope is the whole of the real surface, so the waves take a share of it and the rest is the width of the glint. The
// bands stand a part of a wavelength apart with the same slope each (Phillips), and end where no pixel resolves them: what
// is under that is roughness.
void Water::Seed(float heading, float wavelength, float slope, float time)
{
    const WaterWaves& law = *g_water_waves;
    const int budget = clampr(ps_r__water_waves, 1, 8);
    int bands = budget;
    while (bands > 0 && wavelength * powf(law.next, float(bands - 1)) < law.shortest)
        --bands;
    // A young sea has a band or two, and one wave a band is corduroy: the rows left over draw the same bands at other
    // headings across the wind.
    const int rows = bands ? budget : 0;

    // Every row has the same slope A * k. The cap only binds past a gale, where the sum of the sines would fold over.
    const float ak = rows ? _sqrt(2.f * (law.share * slope / float(rows))) : 0.f;
    const float steep = ak * float(rows);
    const float cap = steep > law.steepest ? law.steepest / steep : 1.f;

    memset(m_now.wave, 0, sizeof(m_now.wave));
    for (int r = 0; r < rows; ++r)
    {
        const int band = r % bands;
        const float k = PI_MUL_2 / (wavelength * powf(law.next, float(band)));
        const float omega = _sqrt(9.81f * k);
        float* row = m_now.wave[r / 4][r % 4];
        row[0] = heading + (law.spread + law.spread_by_band * float(band)) * law.across[r / bands];
        row[1] = k;
        row[2] = (ak / k) * cap;
        // The shader's phase is k * x - omega * t + phi by a clock that never stops: phi takes the jump of a new omega
        // out of it, or the whole surface would flash.
        const float carry = m_omega[r] > 0.f ? (omega - m_omega[r]) * time : 0.f;
        row[3] = wrap_pi(float(r) * 2.399963f + carry); // the golden angle: the crests never line up
        m_omega[r] = omega;
    }
    m_now.body.w = float(rows);
}

void Water::Eye()
{
    // The column and not the bare map: a sheet of the pond outside lies over many a cellar.
    const Fvector& eye = Device.vCameraPosition;
    float surface, bed;
    const bool under = m_map.ColumnAt(eye, surface, bed, &m_eye);
    m_now.eye_depth = under ? surface - eye.y : 0.f;
    m_now.eye_surface = under ? surface : 0.f;
}
} // namespace env
