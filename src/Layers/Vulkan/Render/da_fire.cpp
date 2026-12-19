// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "da_fire.h"
#include "ParticleEffectDef.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/Environment.h"
#include "xrCDB/xrCDB.h"
#include "Layers/Vulkan/Backend/3DFluid/FluidData.h"
#include "Layers/Vulkan/Backend/3DFluid/FluidManager.h"
#include "Layers/Vulkan/Backend/GpuTimers.h"

#include <algorithm>
#include <atomic>
#include <mutex>

namespace xray::render::RENDER_NAMESPACE::PS
{
namespace
{
xr_vector<SDaFirePreset> g_presets;
bool g_presets_loaded = false;

// Every [shader_fire_<name>] and [shader_blast_<name>] section of dead_air_x64_fire.ltx is a
// preset; the blast sections carry the same combustion keys and their own source.
void load_presets()
{
    g_presets_loaded = true;
    string_path path;
    FS.update_path(path, "$game_config$", "dead_air_x64_fire.ltx");
    if (!FS.exist(path))
        return;
    CInifile ini(path, TRUE);
    constexpr cpcstr prefix = "shader_fire_";
    constexpr cpcstr prefix_blast = "shader_blast_";
    // What the volume takes differently from a preset the DirectX renderers read as well: a section that inherits it.
    constexpr cpcstr prefix_volume = "shader_volume_";
    const size_t prefix_len = xr_strlen(prefix);
    const size_t prefix_blast_len = xr_strlen(prefix_blast);
    for (const CInifile::Sect* sect : ini.sections())
    {
        pcstr n = sect->Name.c_str();
        const bool is_blast = 0 == strncmp(n, prefix_blast, prefix_blast_len);
        if (!is_blast && strncmp(n, prefix, prefix_len) != 0)
            continue;
        SDaFirePreset p;
        p.blast = is_blast;
        p.name = n + (is_blast ? prefix_blast_len : prefix_len);
        string256 volume;
        strconcat(sizeof(volume), volume, prefix_volume, p.name.c_str());
        if (!is_blast && ini.section_exist(volume))
            n = volume;
        const auto rf = [&](cpcstr key, float def) { return ini.line_exist(n, key) ? ini.r_float(n, key) : def; };
        p.base_height = rf("base_height", p.base_height);
        p.radius = std::max(0.05f, rf("radius", p.radius));
        p.intensity = rf("intensity", p.intensity);
        p.smoke = ini.line_exist(n, "smoke") ? ini.r_bool(n, "smoke") : p.smoke;
        p.smoke_rate = rf("smoke_rate", p.smoke_rate);
        p.smoke_life = std::max(1.f, rf("smoke_life", p.smoke_life));
        p.smoke_alpha = clampr(rf("smoke_alpha", p.smoke_alpha), 0.f, 1.f);
        p.smoke_size = std::max(0.05f, rf("smoke_size", p.smoke_size));
        p.smoke_grey = clampr(rf("smoke_grey", p.smoke_grey), 0.f, 1.f);
        p.heat_kw = std::max(5.f, rf("heat_kw", p.heat_kw));
        p.fl_base = rf("fluid_base", p.fl_base);
        p.fl_bed = std::max(0.05f, rf("fluid_bed", p.fl_bed));
        p.fl_radius = rf("fluid_radius", p.fl_radius);
        p.fl_cell = clampr(rf("fluid_cell", p.fl_cell), 0.015f, 0.12f);
        p.fl_ignition = rf("fluid_ignition", p.fl_ignition);
        p.fl_burn = rf("fluid_burn", p.fl_burn);
        p.fl_fuel_per_burn = std::max(0.01f, rf("fluid_fuel_per_burn", p.fl_fuel_per_burn));
        p.fl_t_per_burn = rf("fluid_t_per_burn", p.fl_t_per_burn);
        p.fl_smoke_per_burn = rf("fluid_smoke_per_burn", p.fl_smoke_per_burn);
        p.fl_cooling = rf("fluid_cooling", p.fl_cooling);
        p.fl_fuel = rf("fluid_fuel", p.fl_fuel);
        p.fl_couple = rf("fluid_couple", p.fl_couple);
        p.fl_expansion = rf("fluid_expansion", p.fl_expansion);
        p.fl_buoyancy = rf("fluid_buoyancy", p.fl_buoyancy);
        p.fl_inject = rf("fluid_inject", p.fl_inject);
        p.fl_wind_relax = rf("fluid_wind_relax", p.fl_wind_relax);
        p.fl_vort = rf("fluid_vorticity", p.fl_vort);
        p.fl_smoke_fade = rf("fluid_smoke_fade", p.fl_smoke_fade);
        p.fl_vel_damp = rf("fluid_vel_damp", p.fl_vel_damp);
        p.fl_iterations = int(clampr(rf("fluid_iterations", float(p.fl_iterations)), 2.f, 48.f));
        p.fl_emission = rf("fluid_emission", p.fl_emission);
        p.fl_flame = rf("fluid_flame", p.fl_flame);
        p.fl_absorb = rf("fluid_absorb", p.fl_absorb);
        p.fl_albedo = rf("fluid_albedo", p.fl_albedo);
        p.fl_ember = rf("fluid_ember", p.fl_ember);
        p.fl_core_t = std::max(0.1f, rf("fluid_core_t", p.fl_core_t));
        p.fl_smoke_gain = rf("fluid_smoke_gain", p.fl_smoke_gain);
        p.fl_absorb_hot = clampr(rf("fluid_absorb_hot", p.fl_absorb_hot), 0.f, 1.f);
        p.fl_shadow = rf("fluid_shadow", p.fl_shadow);
        p.fl_shadow_step = std::max(0.1f, rf("fluid_shadow_step", p.fl_shadow_step));
        p.fl_lift = rf("fluid_smoke_lift", p.fl_lift);
        p.fl_douse = rf("fluid_douse", p.fl_douse);
        p.fl_smoulder = rf("fluid_smoulder", p.fl_smoulder);
        p.fl_smoulder_soot = rf("fluid_smoulder_soot", p.fl_smoulder_soot);
        p.fl_smoulder_rate = rf("fluid_smoulder_rate", p.fl_smoulder_rate);
        p.fl_emis_pow = std::max(0.5f, rf("fluid_emission_pow", p.fl_emis_pow));
        p.fl_ceiling = std::max(0.f, rf("fluid_ceiling", p.fl_ceiling));
        p.fl_detail = clampr(rf("fluid_detail", p.fl_detail), 0.f, 4.f);
        p.fl_detail_size = std::max(0.02f, rf("fluid_detail_size", p.fl_detail_size));
        p.fl_detail_rise = rf("fluid_detail_rise", p.fl_detail_rise);
        p.fl_steam = clampr(rf("fluid_steam", p.fl_steam), 0.f, 1.f);
        p.fl_steam_fade = std::max(0.f, rf("fluid_steam_fade", p.fl_steam_fade));
        p.fl_steam_plume = std::max(0.f, rf("fluid_steam_plume", p.fl_steam_plume));
        p.fl_edge_fade = std::max(1.f, rf("fluid_edge_fade", p.fl_edge_fade));
        p.fl_drain_band = std::max(1.f, rf("fluid_drain_band", p.fl_drain_band));
        p.fl_drain = clampr(rf("fluid_drain", p.fl_drain), 0.5f, 1.f);
        p.bl_radius = std::max(0.1f, rf("blast_radius", p.bl_radius));
        p.bl_lift = rf("blast_lift", p.bl_lift);
        p.bl_duration = std::max(0.3f, rf("blast_duration", p.bl_duration));
        p.bl_inject = std::max(0.01f, rf("blast_inject", p.bl_inject));
        p.bl_speed = rf("blast_speed", p.bl_speed);
        p.bl_cell = clampr(rf("blast_cell", p.bl_cell), 0.02f, 0.25f);
        p.bl_ground = rf("blast_ground", p.bl_ground);
        p.bl_pilot = std::max(0.05f, rf("blast_pilot", p.bl_pilot));
        p.bl_ring = rf("blast_ring", p.bl_ring);
        p.bl_dust = rf("blast_dust", p.bl_dust);
        p.bl_div = rf("blast_divergence", p.bl_div);
        p.bl_div_tau = std::max(0.01f, rf("blast_divergence_tau", p.bl_div_tau));
        p.bl_div_neg = rf("blast_divergence_neg", p.bl_div_neg);
        p.bl_div_neg_tau = std::max(0.01f, rf("blast_divergence_neg_tau", p.bl_div_neg_tau));
        p.bl_fade = std::max(0.05f, rf("blast_fade", p.bl_fade));
        p.bl_wind_floor = clampr(rf("blast_wind_floor", p.bl_wind_floor), 0.f, 1.f);
        g_presets.push_back(p);
    }
}

// Smoke billboards carry the puff's noise seed, age, the fire's light on it and its radius
// beside the usual position, colour and corner.
struct SSmokeVertex
{
    Fvector p;
    u32 c;
    Fvector2 t;
    Fvector4 e;
};

VertexElement smoke_decl[] =
{
    {0, 0, gvk::DECLTYPE_FLOAT3, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_POSITION, 0},
    {0, 12, gvk::DECLTYPE_COLOR, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_COLOR, 0},
    {0, 16, gvk::DECLTYPE_FLOAT2, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_TEXCOORD, 0},
    {0, 24, gvk::DECLTYPE_FLOAT4, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_TEXCOORD, 1},
    gvk::DECL_END()
};

// Every fire burns on a grid of its own: the manager keeps a volume per fire and shares only its scratch targets.
// Where more fires want one than r__fire_fluid_grids allows, the nearest hold them and the rest are not drawn. A
// fire's claim stands for a second after it was made: a fire no pass reaches (behind the player, behind a wall) is
// updated a few times a second, and its grid is not given away between two of its updates. Effects update in
// parallel: the list is under one lock.
constexpr int g_fluid_max = 6;
constexpr float g_fluid_claim_life = 1.f;
struct SFluidClaim
{
    CDaFireEffect* fx;
    float rank;
    float time;
};
SFluidClaim g_fluid_claims[g_fluid_max];
int g_fluid_claim_n = 0;
u32 g_fluid_frame = u32(-1);
std::mutex g_fluid_lock;
// The frame a grid was last built on: building one voxelises the level round it, so a camp's fires coming into range
// together build one a frame.
u32 g_fluid_built = u32(-1);
// When the level came up (Device.fTimeGlobal), below zero while it has not: a fire that starts to play on a level
// long up was lit, one that plays as the level comes up was burning already.
std::atomic<float> g_level_up{-1.f};

void fluid_forget(const CDaFireEffect* fx)
{
    std::scoped_lock lock(g_fluid_lock);
    g_fluid_claim_n = int(std::remove_if(g_fluid_claims, g_fluid_claims + g_fluid_claim_n,
                              [fx](const SFluidClaim& c) { return c.fx == fx; }) - g_fluid_claims);
}

float axis_of(const Fvector& v, int a) { return a == 0 ? v.x : (a == 1 ? v.y : v.z); }

// Sutherland-Hodgman against one axis-aligned plane, so a terrain triangle metres across is
// cut down to the piece that is actually inside the box before it is sampled.
void clip_axis(xr_vector<Fvector>& poly, xr_vector<Fvector>& tmp, int axis, float value, bool keepGreater)
{
    tmp.clear();
    const size_t n = poly.size();
    for (size_t i = 0; i < n; ++i)
    {
        const Fvector& A = poly[i];
        const Fvector& B = poly[(i + 1) % n];
        const float da = keepGreater ? axis_of(A, axis) - value : value - axis_of(A, axis);
        const float db = keepGreater ? axis_of(B, axis) - value : value - axis_of(B, axis);
        if (da >= 0.f)
            tmp.push_back(A);
        if ((da >= 0.f) != (db >= 0.f))
        {
            Fvector P;
            P.lerp(A, B, da / (da - db));
            tmp.push_back(P);
        }
    }
    poly.swap(tmp);
}

// A blast's step, and the step the presets' rates were tuned at; every rate and length in a preset is converted with
// the step a grid takes (CDaFireEffect::fluid_step).
constexpr float g_fluid_step = 1.f / 60.f;
// A grid that comes up under a fire already burning starts empty: it runs unseen for this many simulated seconds, in
// steps of this length, until the plume stands in it. Under a fire lit before the player's eyes it runs unseen for
// less: until the bed has caught, which is three seconds of nothing to look at otherwise, and no further - the flame
// growing out of the wood is the part worth seeing.
constexpr float g_fluid_warmup = 3.5f;
constexpr float g_fluid_warmup_lit = 2.0f;
constexpr float g_fluid_warm_step = 1.f / 20.f;

// A puff's quad in the QuadIB corner order (bottom-left, top-left, bottom-right, top-right).
void fill_quad(SSmokeVertex*& pv, const Fvector& c, const Fvector& right, const Fvector& top, u32 clr,
    const Fvector4& extra)
{
    Fvector a, b;
    a.sub(top, right);
    b.add(top, right);
    Fvector p;
    p.sub(c, b);
    pv->p = p; pv->c = clr; pv->t.set(0.f, 1.f); pv->e = extra; ++pv;
    p.add(c, a);
    pv->p = p; pv->c = clr; pv->t.set(0.f, 0.f); pv->e = extra; ++pv;
    p.sub(c, a);
    pv->p = p; pv->c = clr; pv->t.set(1.f, 1.f); pv->e = extra; ++pv;
    p.add(c, b);
    pv->p = p; pv->c = clr; pv->t.set(1.f, 0.f); pv->e = extra; ++pv;
}
} // namespace

const SDaFirePreset* SDaFirePreset::find(const shared_str& name)
{
    if (!g_presets_loaded)
        load_presets();
    if (!name.size() || 0 == xr_strcmp(name.c_str(), "off"))
        return nullptr;
    for (const SDaFirePreset& p : g_presets)
        if (0 == xr_strcmp(p.name.c_str(), name.c_str()))
            return &p;
    Msg("! [fire] shader fire preset [%s] is not in dead_air_x64_fire.ltx, the effect draws nothing", name.c_str());
    return nullptr;
}

CDaFireEffect::CDaFireEffect() = default;

CDaFireEffect::~CDaFireEffect()
{
    fluid_forget(this);
    fluid_destroy();
    CDaFireEffect::OnDeviceDestroy();
}

// The grid box: the fire's own metre-scale piece of the world, wide enough for the flame and
// tall enough for the first couple of metres of plume. The transform's scale has to be uniform
// and equal to one cell times the largest grid dimension - the renderer folds the grid's own
// aspect ratio in afterwards.
void CDaFireEffect::fluid_create()
{
    if (m_fluid || !m_preset)
        return;
    //  Building it is expensive; if it cannot be built yet, wait rather than try every frame.
    if (m_fluid_retry > 0.f)
    {
        m_fluid_retry -= Device.fTimeDelta;
        return;
    }
    m_fluid_retry = 2.f;
    const int W = FluidManager.GetTextureWidth();
    const int H = FluidManager.GetTextureHeight();
    const int D = FluidManager.GetTextureDepth();
    if (W <= 0 || H <= 0 || D <= 0)
        return;

    const bool blast = m_preset->blast;
    m_fluid_cell = blast ? m_preset->bl_cell : m_preset->fl_cell;
    const int maxDim = _max(W, _max(H, D));
    fluid_place(m_fluid_cell);

    //  A blast has two seconds to live and cannot afford a triangle sweep of the level; the
    //  ground under it is what shapes it, and that is a grid of downward rays.
    //  A campfire keeps its voxelised level between grids (it does not move; built again, the grid cost a 30 ms frame
    //  every time it passed between two fires).
    if (m_fluid_obst && (blast || m_obst_at.distance_to_sqr(origin()) > 1e-4f))
        _RELEASE(m_fluid_obst);
    if (blast ? !fluid_ground() : (!m_fluid_obst && !fluid_voxelize()))
        return;
    m_obst_at = origin();

    Fmatrix scale, translate, transform;
    const float s = m_fluid_cell * float(maxDim);
    scale.scale(s, s, s);
    translate.translate(m_fluid_centre);
    transform.mul(translate, scale);

    CFluidData::Settings settings;
    settings.m_SimulationType = CFluidData::ST_DA_FIRE;
    settings.m_fHemi = 0.35f;
    settings.m_fConfinementScale = m_preset->fl_vort;
    //  Every channel fades on its own terms inside the shader, so nothing is scaled here.
    settings.m_fDecay = 1.f;
    settings.m_fGravityBuoyancy = 0.f;

    m_fluid = std::make_unique<CFluidData>();
    m_fluid->InitProcedural(transform, settings);
    m_fluid->SetStaticObstacles(m_fluid_obst);
    m_fluid_retry = 0.f;
    m_fluid_time = 0.f;
    m_fluid_h = 0.f;
    m_fluid_acc = 0.f;
    m_fluid_coarse = false;
    //  Lit before the player's eyes, a fire is shown from its first flame: as its bed catches. Under one that was
    //  burning already the grid runs unseen until its plume stands (fluid_render).
    const float up = g_level_up.load(std::memory_order_relaxed);
    m_fluid_lit = !blast && m_since_play < 2.f && up >= 0.f && Device.fTimeGlobal - up > 5.f &&
        Device.vCameraPosition.distance_to_sqr(origin()) < 30.f * 30.f;
    fluid_params(g_fluid_step, 1.f);
    if (blast)
        Msg("* [fire] blast [%s] from [%s], %.2f m/cell, box %.1f x %.1f m at %.1f %.1f %.1f",
            m_preset->name.c_str(), (m_Def && m_Def->Name()) ? m_Def->Name() : "?", m_fluid_cell,
            m_fluid_cell * float(W), m_fluid_cell * float(H), origin().x, origin().y + m_preset->bl_lift, origin().z);
}

// The level itself, turned into the occupancy volume the simulation treats as solid. The wood,
// the ground and anything else standing in the box are all just cells here, which is what lets
// the flame's base follow whatever it is actually burning on.
bool CDaFireEffect::fluid_voxelize()
{
    if (!g_pGameLevel)
        return false;
    const CDB::MODEL* model = g_pGameLevel->ObjectSpace.GetStaticModel();
    if (!model)
        return false;

    const int W = FluidManager.GetTextureWidth();
    const int H = FluidManager.GetTextureHeight();
    const int D = FluidManager.GetTextureDepth();
    const float cell = m_fluid_cell;
    const Fvector C = m_fluid_centre;
    Fvector half;
    half.set(cell * float(W) * 0.5f, cell * float(H) * 0.5f, cell * float(D) * 0.5f);

    xr_vector<u8> vox(size_t(W) * size_t(H) * size_t(D), 0);

    CDB::COLLIDER xrc;
    xrc.r_clear();
    xrc.box_query(CDB::OPT_FULL_TEST, model, C, half);
    const size_t hits = xrc.r_count();
    if (!hits)
        return false;

    const CDB::TRI* tris = model->get_tris();
    const Fvector* verts = model->get_verts();
    const CDB::RESULT* rb = xrc.r_begin();

    xr_vector<Fvector> poly, tmp;
    poly.reserve(16);
    tmp.reserve(16);

    Fvector lo, hi;
    lo.sub(C, half);
    hi.add(C, half);

    size_t marked = 0;
    for (size_t t = 0; t < hits; ++t)
    {
        const CDB::TRI& tri = tris[rb[t].id];
        poly.clear();
        poly.push_back(verts[tri.verts[0]]);
        poly.push_back(verts[tri.verts[1]]);
        poly.push_back(verts[tri.verts[2]]);
        for (int a = 0; a < 3 && poly.size() >= 3; ++a)
        {
            clip_axis(poly, tmp, a, axis_of(lo, a), true);
            if (poly.size() >= 3)
                clip_axis(poly, tmp, a, axis_of(hi, a), false);
        }
        if (poly.size() < 3)
            continue;

        //  Fan the clipped polygon and splat each piece a little denser than one sample per
        //  cell, so nothing thin slips between two samples.
        for (size_t f = 2; f < poly.size(); ++f)
        {
            const Fvector& a = poly[0];
            const Fvector& b = poly[f - 1];
            const Fvector& c = poly[f];
            const float e = _max(a.distance_to(b), _max(a.distance_to(c), b.distance_to(c)));
            const int n = clampr(iCeil(e / (cell * 0.4f)), 1, 320);
            const float inv = 1.f / float(n);
            for (int i = 0; i <= n; ++i)
            {
                for (int j = 0; j <= n - i; ++j)
                {
                    const float u = float(i) * inv;
                    const float v = float(j) * inv;
                    Fvector p;
                    p.x = a.x + (b.x - a.x) * u + (c.x - a.x) * v;
                    p.y = a.y + (b.y - a.y) * u + (c.y - a.y) * v;
                    p.z = a.z + (b.z - a.z) * u + (c.z - a.z) * v;
                    //  Grid y runs downward, and the depth slices are sampled half a texel in.
                    const int cx = iFloor((p.x - C.x) / cell + float(W) * 0.5f);
                    const int cy = iFloor(float(H) * 0.5f - (p.y - C.y) / cell);
                    const int cz = iFloor((p.z - C.z) / cell + float(D) * 0.5f - 0.5f);
                    if (cx < 0 || cx >= W || cy < 0 || cy >= H || cz < 0 || cz >= D)
                        continue;
                    u8& b8 = vox[size_t(cz) * size_t(W) * size_t(H) + size_t(cy) * size_t(W) + size_t(cx)];
                    if (!b8)
                    {
                        b8 = 255;
                        ++marked;
                    }
                }
            }
        }
    }
    xrc.r_clear();

    if (!marked)
        return false;

    gvk::Texture3DDesc desc{};
    desc.Width = W;
    desc.Height = H;
    desc.Depth = D;
    desc.MipLevels = 1;
    desc.Format = gvk::FORMAT_R8_UNORM;
    desc.Usage = gvk::USAGE_IMMUTABLE;
    desc.BindFlags = gvk::BIND_SHADER_RESOURCE;

    gvk::SubresourceData init{};
    init.pSysMem = vox.data();
    init.SysMemPitch = UINT(W);
    init.SysMemSlicePitch = UINT(W * H);

    _RELEASE(m_fluid_obst);
    if (FAILED(HW.pDevice->CreateTexture3D(&desc, &init, &m_fluid_obst)))
        return false;
    //  How much of the bed the flame can actually take hold on: an empty cell with a solid one
    //  within two below it, inside the disc and the bed's height. A pile of sticks at this
    //  resolution can leave almost none, and then there is nowhere for a flame to stand.
    {
        const float rad = ((m_preset->fl_radius > 0.f) ? m_preset->fl_radius : m_preset->radius * 1.15f) / cell;
        const float bed = m_preset->fl_bed / cell;
        const Fvector O = origin();
        const float sx = (O.x - C.x) / cell + float(W) * 0.5f;
        const float sy = float(H) * 0.5f - (O.y + m_preset->fl_base - C.y) / cell;
        const float sz = (O.z - C.z) / cell + float(D) * 0.5f - 0.5f;
        const auto solid = [&](int x, int y, int z) {
            return x >= 0 && x < W && y >= 0 && y < H && z >= 0 && z < D &&
                vox[size_t(z) * size_t(W) * size_t(H) + size_t(y) * size_t(W) + size_t(x)] != 0;
        };
        int anchors = 0;
        int topY = H;
        for (int z = 0; z < D; ++z)
            for (int y = 0; y < H; ++y)
                for (int x = 0; x < W; ++x)
                {
                    const float dx = float(x) - sx, dz = float(z) - sz, dy = float(y) - sy;
                    if (dx * dx + dz * dz > rad * rad || _abs(dy) > bed || solid(x, y, z))
                        continue;
                    if (solid(x, y + 1, z) || solid(x, y + 2, z))
                    {
                        ++anchors;
                        if (y < topY)
                            topY = y;
                    }
                }
        const float topWorld = (topY < H) ? (C.y + cell * (float(H) * 0.5f - float(topY))) : O.y;
        Msg("* [fire] fluid campfire at %.1f %.1f %.1f: %u solid cell(s), %d anchor(s), fuel bed up to %+.2f m",
            O.x, O.y, O.z, u32(marked), anchors, topWorld - O.y);
    }
    return true;
}

// The ground under a blast, as occupancy: one downward ray every other column, and every cell
// below the height it found is solid. A fireball is shaped by the surface it is born on far
// more than by anything standing around it, and this costs a fraction of a triangle sweep.
bool CDaFireEffect::fluid_ground()
{
    if (!g_pGameLevel)
        return false;
    const CDB::MODEL* model = g_pGameLevel->ObjectSpace.GetStaticModel();
    if (!model)
        return false;

    const int W = FluidManager.GetTextureWidth();
    const int H = FluidManager.GetTextureHeight();
    const int D = FluidManager.GetTextureDepth();
    const float cell = m_fluid_cell;
    const Fvector C = m_fluid_centre;
    const float top = C.y + cell * float(H) * 0.5f;
    const float span = cell * float(H);

    constexpr int step = 2;
    const int nx = W / step + 1;
    const int nz = D / step + 1;
    xr_vector<float> height(size_t(nx) * size_t(nz), -flt_max);

    CDB::COLLIDER xrc;
    const Fvector down{0.f, -1.f, 0.f};
    for (int zi = 0; zi < nz; ++zi)
    {
        for (int xi = 0; xi < nx; ++xi)
        {
            Fvector from;
            from.set(C.x + cell * (float(xi * step) - float(W) * 0.5f), top,
                C.z + cell * (float(zi * step) + 0.5f - float(D) * 0.5f));
            xrc.r_clear();
            xrc.ray_query(CDB::OPT_ONLYNEAREST, model, from, down, span);
            if (xrc.r_count())
                height[size_t(zi) * size_t(nx) + size_t(xi)] = top - xrc.r_begin()->range;
        }
    }
    xrc.r_clear();

    xr_vector<u8> vox(size_t(W) * size_t(H) * size_t(D), 0);
    size_t marked = 0;
    for (int z = 0; z < D; ++z)
    {
        const int zi = _min(z / step, nz - 1);
        for (int x = 0; x < W; ++x)
        {
            const float h = height[size_t(zi) * size_t(nx) + size_t(_min(x / step, nx - 1))];
            if (h == -flt_max)
                continue;
            //  Grid y runs downward: everything from the ground down is solid.
            const int y0 = iCeil(float(H) * 0.5f - (h - C.y) / cell);
            for (int y = _max(0, y0); y < H; ++y)
            {
                vox[size_t(z) * size_t(W) * size_t(H) + size_t(y) * size_t(W) + size_t(x)] = 255;
                ++marked;
            }
        }
    }
    //  No ground inside the box is a perfectly good answer - a charge can go off on a roof,
    //  over a drop, or in mid air. The volume is then simply all air, and the fireball is a
    //  free one. What must not happen is the effect being cancelled for it.

    gvk::Texture3DDesc desc{};
    desc.Width = W;
    desc.Height = H;
    desc.Depth = D;
    desc.MipLevels = 1;
    desc.Format = gvk::FORMAT_R8_UNORM;
    desc.Usage = gvk::USAGE_IMMUTABLE;
    desc.BindFlags = gvk::BIND_SHADER_RESOURCE;

    gvk::SubresourceData init{};
    init.pSysMem = vox.data();
    init.SysMemPitch = UINT(W);
    init.SysMemSlicePitch = UINT(W * H);

    _RELEASE(m_fluid_obst);
    return SUCCEEDED(HW.pDevice->CreateTexture3D(&desc, &init, &m_fluid_obst));
}

// Everything the passes read, converted from metres and seconds into cells and steps.
void CDaFireEffect::fluid_params(float h, float carry)
{
    if (!m_fluid || !m_preset)
        return;
    const SDaFirePreset& P = *m_preset;
    const int W = FluidManager.GetTextureWidth();
    const int H = FluidManager.GetTextureHeight();
    const int D = FluidManager.GetTextureDepth();
    const float cell = m_fluid_cell;
    const Fvector C = m_fluid_centre;
    const Fvector O = origin();

    CFluidData::Settings settings = m_fluid->GetSettings();
    CFluidData::DaFireParams& f = settings.m_DaFire;

    const float srcY = O.y + (P.blast ? P.bl_lift : P.fl_base);
    f.m_vSource.set((O.x - C.x) / cell + float(W) * 0.5f, float(H) * 0.5f - (srcY - C.y) / cell,
        (O.z - C.z) / cell + float(D) * 0.5f - 0.5f);
    f.m_fRadius = ((P.fl_radius > 0.f) ? P.fl_radius : P.radius * 1.15f) / cell;
    f.m_fBedRange = P.fl_bed / cell;

    //  A blast throws its charge in over the first moments and then only burns what it has.
    //  The envelope is squared so the first frames get most of it.
    if (P.blast)
    {
        const float k = 1.f - clampr(m_blast_t / P.bl_inject, 0.f, 1.f);
        f.m_fBlastInject = k * k;
        f.m_fBlastRadius = P.bl_radius / cell;
        f.m_fBlastSpeed = P.bl_speed * h / cell;
        f.m_fBlastPilot = P.bl_pilot;
        f.m_fGroundJet = P.bl_ring;
        f.m_fGroundDust = P.bl_dust;
        //  The ground run outlives the charge by a good half second: that is how long a real
        //  ring keeps travelling before it runs out of the push that started it.
        const float rk = 1.f - clampr(m_blast_t / (P.bl_inject * 4.f), 0.f, 1.f);
        f.m_fRingEnv = rk * rk;
        const float e1 = expf(-m_blast_t / P.bl_div_tau);
        const float e2 = expf(-m_blast_t / P.bl_div_neg_tau);
        f.m_fBlastDiv = (P.bl_div * e1 - P.bl_div * P.bl_div_neg * (1.f - e1) * e2) * h;
        f.m_fWindFloor = P.bl_wind_floor;
    }
    else
    {
        f.m_fBlastInject = 0.f;
        f.m_fBlastRadius = 0.f;
        f.m_fBlastSpeed = 0.f;
        f.m_fBlastPilot = 0.f;
        f.m_fGroundJet = 0.f;
        f.m_fGroundDust = 0.f;
        f.m_fRingEnv = 0.f;
        f.m_fBlastDiv = 0.f;
        f.m_fWindFloor = 0.f;
    }

    f.m_fIgnition = P.fl_ignition;
    f.m_fBurnPerT = P.fl_burn * h;
    f.m_fTPerBurn = P.fl_t_per_burn;
    f.m_fCooling = P.fl_cooling * h;
    f.m_fFuelPerBurn = P.fl_fuel_per_burn;
    f.m_fSmokePerBurn = P.fl_smoke_per_burn;
    f.m_fExpansion = P.fl_expansion;
    //  The one line the whole going-out sequence hangs on: the fuel top-up and the pilot that
    //  keeps the bed alight are the same branch in the shader, so taking this to zero stops
    //  both. Nothing else in the simulation needs to know the fire is going out.
    //  A bed that lights all at once throws a ball of burning gas: it takes over the grid's first second instead.
    const float lit = P.blast ? 1.f : clampr(m_fluid_time / 1.2f, 0.f, 1.f);
    f.m_fFuelTarget = P.fl_fuel * douse_k() * lit * lit * (3.f - 2.f * lit);
    f.m_fCouple = P.fl_couple * h;
    //  Soot at the bed with no fuel and no heat behind it - the steaming afterwards.
    f.m_fSmoulder = P.fl_smoulder_soot * smoulder_k();

    //  The wind, on the grid's axes: world up is -y here. A velocity of one means one cell
    //  per step, so metres per second turn into cells with the step and the cell size.
    const float toCells = h / cell;
    f.m_vWind.set(m_wind.x * toCells, -m_wind.y * toCells, m_wind.z * toCells);
    f.m_fWindRelax = P.fl_wind_relax * h;

    //  An acceleration in m/s2 moves a cell-per-step velocity by a*h*h/cell.
    f.m_fBuoyancy = P.fl_buoyancy * h * h / cell;
    //  What a step adds to the flow goes with the square of its length, like the buoyancy; the share of a cell's
    //  burning the shaders read is a step's, and is brought back to the reference step's.
    const float steps_ref = h / g_fluid_step;
    f.m_fInject = P.fl_inject * toCells * steps_ref;
    f.m_fBurnScale = 1.f / steps_ref;
    f.m_fTime = m_fluid_time;
    //  A flame burns its soot off as it goes; what a doused bed gives off has no flame to do it and hangs on.
    f.m_fSmokeFade = std::max(0.f, 1.f - (!P.blast && m_dying > 0.f ? P.fl_steam_fade : P.fl_smoke_fade) * h);
    f.m_fVelDamp = std::max(0.f, 1.f - P.fl_vel_damp * h) * carry;
    //  Cetegen: a pool fire puffs at about 1.5/sqrt(D) Hz.
    f.m_fPuff = 1.5f / _sqrt(_max(0.2f, 2.f * P.radius));
    f.m_iIterations = P.fl_iterations;

    //  Water takes the glow out of a flame before the heat is gone: what still burns over a doused bed burns dull.
    const float glow_left = P.blast ? 1.f : 0.3f + 0.7f * douse_k();
    f.m_fEmission = (P.fl_ceiling > 0.f ? P.fl_flame : P.fl_emission) * P.intensity * glow_left;
    f.m_fAbsorb = P.fl_absorb;
    //  What a doused bed gives off is steam as much as smoke: lighter than a burning fire's. The albedo is the whole
    //  volume's, and the soot the flame left standing over the bed is not steam: the change waits for that smoke to
    //  rise away, so the steam comes up grey and whitens.
    const float steam_k = P.blast ? 0.f : clampr((m_dying - 0.5f * P.fl_douse) / 1.5f, 0.f, 1.f);
    f.m_fAlbedo = P.fl_albedo + (P.fl_steam - P.fl_albedo) * steam_k * steam_k * (3.f - 2.f * steam_k);
    f.m_fEmber = P.fl_ember;
    f.m_fCoreT = P.fl_core_t;
    f.m_fSmokeGain = P.fl_smoke_gain;
    f.m_fFade = m_fluid_fade;
    f.m_fHotAbsorb = P.fl_absorb_hot;
    f.m_fCeiling = P.fl_ceiling;
    f.m_fDetail = P.fl_detail;
    f.m_fDetailTile = 1.f / P.fl_detail_size;
    f.m_fDetailRise = P.fl_detail_rise;
    f.m_fCellMetres = cell;
    //  The frame's clock, not the simulation's: a grid far off steps a few times a second, the noise runs on.
    f.m_fRenderTime = fmodf(m_time, 3600.f);
    f.m_fSootGlow = (!P.blast && m_dying > 0.f) ? clampr(1.f - m_dying / 0.3f, 0.f, 1.f) : 1.f;
    f.m_fSpeedLimit = 3.f * std::max(1.f, h / g_fluid_step);

    //  One step toward the sun, in the grid's texture space: the box is an axis-aligned
    //  scale, so a world direction is just divided by the box's size on each axis, and the
    //  texture's y runs the other way from the world's.
    const auto& env = g_pGamePersistent->Environment();
    Fvector sun = env.CurrentEnv.sun_dir;
    sun.invert();
    sun.normalize_safe();
    f.m_vSunStep.set(sun.x * P.fl_shadow_step / (cell * float(W)),
        -sun.y * P.fl_shadow_step / (cell * float(H)), sun.z * P.fl_shadow_step / (cell * float(D)));
    f.m_vSunColor.set(env.CurrentEnv.sun_color.x, env.CurrentEnv.sun_color.y, env.CurrentEnv.sun_color.z);
    f.m_fShadow = P.fl_shadow;
    //  The same while a fire goes out: the plume over a flame draws the air up through it, and a lift that changed
    //  with the fire's state let the flame stand up as a ball the moment it was doused.
    f.m_fSmokeLift = P.fl_lift * h * h / cell;
    f.m_fEmisPow = P.fl_emis_pow;
    f.m_fEdgeFade = P.fl_edge_fade;
    f.m_fDrainBand = P.fl_drain_band;
    f.m_fDrainRate = P.fl_drain;
    //  The light the flame throws back into its own plume.
    f.m_vFireLight.set(1.f, 0.42f, 0.13f);
    //  It is the flame's, and goes with the flame: the steam off a doused bed is dense and white, and what was left
    //  of that light stood in it as a column of yellow fire.
    const float flame_left = P.blast ? 1.f : douse_k();
    f.m_vFireLight.mul(0.7f * P.intensity * flame_left * flame_left * flame_left);

    //  Confinement on a schedule for a blast: nothing while the charge is still expanding
    //  cleanly, hard through the moments the fireball's surface is breaking into lobes, then
    //  down to a level that keeps the smoke churning without shredding it.
    settings.m_fConfinementScale = P.fl_vort * steps_ref;
    if (P.blast)
    {
        const float ramp = clampr((m_blast_t - 0.02f) / 0.05f, 0.f, 1.f);
        settings.m_fConfinementScale = P.fl_vort * ramp * (0.4f + 0.6f * expf(-m_blast_t / 0.55f));
    }
    m_fluid->SetSettings(settings);
}

// Where the billboard plume takes over from the grid: the top of the box, carried downwind by
// however far the wind would have pushed it on the way up.
Fvector CDaFireEffect::fluid_plume_start() const
{
    Fvector p = m_fluid_centre;
    const float top = m_fluid_cell * float(FluidManager.GetTextureHeight()) * 0.5f;
    const float rise = 2.6f;
    p.y += top - 0.12f;
    p.x += m_wind.x * (top / rise);
    p.z += m_wind.z * (top / rise);
    return p;
}

void CDaFireEffect::fluid_destroy(bool keep_obstacles)
{
    m_fluid.reset();
    if (!keep_obstacles)
        _RELEASE(m_fluid_obst);
    m_fluid_time = 0.f;
    m_fluid_h = 0.f;
}

// The grid box's centre for a cell size: the floor of the box sits below the source so the ground under it - and the
// way a fireball spreads along that ground - is inside; the rest is headroom for the plume.
void CDaFireEffect::fluid_place(float cell)
{
    const bool blast = m_preset->blast;
    const Fvector O = origin();
    const float srcY = O.y + (blast ? m_preset->bl_lift : m_preset->fl_base);
    const float below = blast ? (m_preset->bl_radius + 0.5f) : 0.6f;
    m_fluid_cell = cell;
    m_fluid_centre.set(O.x, srcY - below + cell * float(FluidManager.GetTextureHeight()) * 0.5f, O.z);
}

// The step a campfire's grid takes. A step costs the same wherever the fire is, so what is spent follows what can be
// seen: the fire the player sits at takes r__fire_fluid_rate steps a second, one across the camp thirty and one down
// the road twenty, and of several fires burning at once the nearest keeps its rate, the second takes half and the
// rest a third. Where the frames are long, one step of twice the length takes the place of two. Every rate of a
// preset and the advection's speed limit follow the step (fluid_params), so a fire burns the same at any of them. A
// blast keeps its own.
float CDaFireEffect::fluid_step()
{
    if (m_preset->blast)
        return g_fluid_step;
    const float most = float(clampr(ps_r__fire_fluid_rate, 20, 60));
    const float d2 = Device.vCameraPosition.distance_to_sqr(origin());
    float rate = d2 < 6.f * 6.f ? most : (d2 < 30.f * 30.f ? 30.f : 20.f);
    rate = std::min(rate, most) / float(clampr(m_fluid_order + 1, 1, 3));
    float h = 1.f / std::max(rate, 15.f);
    if (Device.fTimeDelta > 1.6f * h)
        m_fluid_coarse = true;
    else if (Device.fTimeDelta < 1.2f * h)
        m_fluid_coarse = false;
    if (m_fluid_coarse)
        h *= 2.f;
    return std::min(h, 1.f / 15.f);
}

void CDaFireEffect::fluid_render(CBackend& cmd_list, bool draw)
{
    if (!m_fluid)
        return;
    (void)cmd_list;

    //  A grid under a fire that was burning already runs unseen until its plume stands: long steps, as many a frame
    //  as a frame can carry, whatever the frame's length. After that the grid keeps real time, two steps a frame at
    //  the most: the rest of a backlog is dropped.
    const bool warming = !m_preset->blast && m_fluid_time < (m_fluid_lit ? g_fluid_warmup_lit : g_fluid_warmup);
    const float h = warming ? g_fluid_warm_step : fluid_step();
    const int most = warming ? 6 : 2;
    m_fluid_acc = warming ? h * float(most) : std::min(m_fluid_acc + std::min(Device.fTimeDelta, 0.1f), h * float(most));
    int steps = 0;
    while (m_fluid_acc >= h && steps < most)
    {
        m_fluid_acc -= h;
        m_fluid_time += h;
        ++steps;
        //  The flow is kept in cells a step. Where the step's length changes - the end of the warm-up, a rung of
        //  the ladder - this one step moves everything by the old flow over the new length and leaves the flow
        //  stored in the new step's cells: without it the flame leapt or sagged at every change.
        const float carry = m_fluid_h > 0.f ? h / m_fluid_h : 1.f;
        m_fluid_h = h;
        fluid_params(h, carry);
        CGpuTimerScope gpu(CGpuTimers::FireSim);
        FluidManager.Update(*m_fluid, carry);
    }
    if (!steps)
        fluid_params(h, 1.f);
    if (draw)
    {
        CGpuTimerScope gpu(CGpuTimers::Fire);
        FluidManager.RenderFluid(*m_fluid);
    }
}

BOOL CDaFireEffect::Compile(CPEDef* def)
{
    m_Def = def;
    m_preset = def ? SDaFirePreset::find(def->m_DaFire) : nullptr;
    m_puffs.reserve(64);
    // No actions, no particles: the PAPI effect behind the base class stays empty.
    RefreshShader();
    return TRUE;
}

void CDaFireEffect::OnDeviceCreate()
{
    // The plume's shader is the visual's own, an "off" preset's too (the graph refuses a visual without one); the
    // volume draws with the fluid backend's.
    geom.create(smoke_decl, RImplementation.Vertex.Buffer(), RImplementation.QuadIB);
    shader.create("da_smoke");
}

void CDaFireEffect::OnDeviceDestroy()
{
    //  The grid belongs to the device: its textures came from it and its size came from the
    //  fluid manager, and neither of those survives a renderer being torn down and remade.
    fluid_destroy();
    geom.destroy();
    shader.destroy();
}

void CDaFireEffect::Play()
{
    if (!m_RT_Flags.is(flRT_Playing))
        m_since_play = 0.f;
    m_RT_Flags.set(flRT_DefferedStop, FALSE);
    m_RT_Flags.set(flRT_Playing, TRUE);
    m_dying = 0.f;
    if (m_preset && m_preset->blast)
    {
        //  A blast starts the moment it is played and lives out its own clock.
        m_blast_t = 0.f;
        m_fluid_retry = 0.f;
        fluid_destroy();
    }
}

//  Going out, in the two shapes the rest of the file wants it in.
//
//  A fire is not switched off. The bed stops feeding the flame over fl_douse seconds - what is
//  already burning above it keeps burning, rises and cools out on its own, because every
//  dissipation term in the simulation runs whether anything is being injected or not. The
//  soaked bed answers with a burst of steam and smoke, and then smokes on: soot with no fuel
//  and no heat behind it, a thin wisp by the end of fl_smoulder. All of it is in the grid.
float CDaFireEffect::douse_k() const
{
    if (m_dying <= 0.f || !m_preset)
        return 1.f;
    return clampr(1.f - m_dying / std::max(m_preset->fl_douse, 0.05f), 0.f, 1.f);
}

float CDaFireEffect::smoulder_k() const
{
    if (m_dying <= 0.f || !m_preset)
        return 0.f;
    const float T = std::max(m_preset->fl_smoulder, 0.1f);
    if (m_dying >= T)
        return 0.f;
    //  Water on a fire: a burst in the first second, then the wet wood smokes on, thinner the whole way. The burst
    //  comes as the flame goes down, not into the flame still standing: there it would only read as more flame.
    const float gone = 1.f - douse_k();
    const float burst = gone * gone * expf(-std::max(0.f, m_dying - m_preset->fl_douse) / 1.1f);
    const float left = clampr(1.f - m_dying / T, 0.f, 1.f);
    const float wisp = 0.5f * clampr(m_dying / 1.5f, 0.f, 1.f) * left * _sqrt(left);
    return burst + wisp;
}

// When a doused fire is over: the bed has stopped smoking and the last of it has left the box.
float CDaFireEffect::dying_end() const
{
    return (m_preset ? std::max(m_preset->fl_smoulder, 1.5f) : 1.5f) + 3.f;
}

void CDaFireEffect::Stop(BOOL bDefferedStop)
{
    if (bDefferedStop && m_preset)
    {
        // The flame dies down over a second and the plume drifts off before the effect ends.
        m_RT_Flags.set(flRT_DefferedStop, TRUE);
        if (m_dying <= 0.f)
            m_dying = 0.001f;
    }
    else
    {
        m_RT_Flags.set(flRT_Playing | flRT_DefferedStop, FALSE);
        m_puffs.clear();
    }
}

Fvector CDaFireEffect::origin() const
{
    return m_RT_Flags.is(flRT_XFORM) ? m_XFORM.c : m_InitialPosition;
}

Fvector CDaFireEffect::flame_base() const
{
    Fvector b = origin();
    b.y = m_bed_valid ? m_bed_y : b.y + m_preset->base_height;
    return b;
}

// The bed the grid finds its fuel on: the first solid face under its source, within the bed's reach.
void CDaFireEffect::find_bed()
{
    const Fvector O = origin();
    if (m_bed_valid && m_bed_from.distance_to_sqr(O) < 0.0025f)
        return;
    m_bed_from = O;
    m_bed_valid = false;
    const CDB::MODEL* model = g_pGameLevel ? g_pGameLevel->ObjectSpace.GetStaticModel() : nullptr;
    if (!model || !m_preset)
        return;
    const float reach = m_preset->fl_bed;
    const Fvector from{O.x, O.y + m_preset->fl_base + reach, O.z};
    CDB::COLLIDER xrc;
    xrc.ray_query(CDB::OPT_ONLYNEAREST, model, from, Fvector{0.f, -1.f, 0.f}, 2.f * reach + 0.3f);
    m_bed_y = xrc.r_count() ? from.y - xrc.r_begin()->range : O.y + m_preset->fl_base;
    m_bed_valid = true;
}

float CDaFireEffect::wind_speed() const
{
    return _sqrt(m_wind.x * m_wind.x + m_wind.z * m_wind.z);
}

void CDaFireEffect::update_smoke(float dt, const Fvector& tip, bool born)
{
    const auto& env = g_pGamePersistent->Environment();
    const SDaFirePreset& P = *m_preset;
    const float uh = wind_speed();
    const Fvector O = origin();

    // The grid carries the flame and the first metres of its smoke; the puffs are born where that smoke leaves the
    // box, and only while the volume under them is shown. A doused fire's plume thins out with its bed: nothing is
    // born down at the bed, the smoke there is the grid's.
    const bool alive = m_dying <= 0.f;
    const float share = alive ? 1.f : P.fl_smoulder_rate * clampr(1.f - m_dying / std::max(P.fl_smoulder, 0.1f), 0.f, 1.f);
    if (P.smoke && born && share > 0.f)
    {
        m_puff_acc += P.smoke_rate * share * dt;
        const float lift = clampr(1.5f * powf(2.f / std::max(uh, 0.7f), 1.f / 3.f), 0.8f, 3.f);
        while (m_puff_acc >= 1.f && m_puffs.size() < 96)
        {
            m_puff_acc -= 1.f;
            SPuff s;
            const float ang = ::Random.randF(0.f, PI_MUL_2);
            const float rr = ::Random.randF(0.f, P.radius * 0.9f);
            s.pos.set(tip.x + _cos(ang) * rr, tip.y + ::Random.randF(-0.1f, 0.1f), tip.z + _sin(ang) * rr);
            s.vel.set(m_wind.x * 0.5f, lift * ::Random.randF(0.85f, 1.15f), m_wind.z * 0.5f);
            s.age = 0.f;
            s.life = P.smoke_life * ::Random.randF(0.75f, 1.25f);
            s.r0 = P.smoke_size * ::Random.randF(0.8f, 1.2f);
            s.seed = ::Random.randF(0.f, 32.f);
            s.dens = alive ? 1.f : P.fl_steam_plume;
            s.rot = ang;
            s.spin = ::Random.randF(-0.35f, 0.35f);
            s.ou_x = s.ou_z = 0.f;
            m_puffs.push_back(s);
        }
    }
    else
        m_puff_acc = 0.f;

    // Briggs' bent-over plume in a few lines: the parcel rises with a buoyancy that decays as
    // (1 + t/0.25)^-1/3 (the x^2/3 trajectory), horizontally it IS the air - the wind of the
    // service at the parcel's own height (the log profile makes smoke aloft run ahead of the
    // flame) plus an Ornstein-Uhlenbeck wander for the turbulence the field does not carry.
    const float qc = 0.7f * P.heat_kw;
    const float ou_tau = 10.f;
    const float ou_sigma = 0.1f * std::max(uh, 0.3f);
    const float ou_k = expf(-dt / ou_tau);
    const float ou_noise = ou_sigma * _sqrt(1.f - ou_k * ou_k);
    for (size_t i = 0; i < m_puffs.size();)
    {
        SPuff& s = m_puffs[i];
        s.age += dt;
        if (s.age >= s.life)
        {
            s = m_puffs.back();
            m_puffs.pop_back();
            continue;
        }
        const float zr = std::max(s.pos.y - tip.y, 0.f);
        const float w_vert = 1.1f * powf(qc / std::max(zr, 0.5f), 1.f / 3.f);
        const float w0 = clampr(1.5f * powf(2.f / std::max(uh, 0.7f), 1.f / 3.f), 0.8f, 3.f);
        const float w_bent = w0 * powf(1.f + s.age / 0.25f, -1.f / 3.f);
        const float bent = clampr(uh / w_vert, 0.f, 1.f);
        float w = 0.6f * w_vert + (w_bent - 0.6f * w_vert) * bent;
        // A doused fire's plume cools out with the flame under it; what is still in the air rises on, barely.
        if (m_dying > 0.f)
            w *= std::max(0.22f, 1.f - m_dying * 0.5f);
        const float above = std::max(s.pos.y - O.y, 0.3f);
        Fvector air = env.WindAt(s.pos, above);
        air.mul(m_wind_exposure);
        s.ou_x = s.ou_x * ou_k + ::Random.randF(-1.f, 1.f) * ou_noise * 1.7f;
        s.ou_z = s.ou_z * ou_k + ::Random.randF(-1.f, 1.f) * ou_noise * 1.7f;
        const Fvector target{air.x + s.ou_x, w, air.z + s.ou_z};
        // Smoke has no inertia of its own; the short relaxation only hides the sampling steps.
        const float k = 1.f - expf(-dt / 0.35f);
        s.vel.x += (target.x - s.vel.x) * k;
        s.vel.y += (target.y - s.vel.y) * k;
        s.vel.z += (target.z - s.vel.z) * k;
        s.pos.mad(s.vel, dt);
        s.rot += s.spin * dt;
        ++i;
    }
}

void CDaFireEffect::OnFrame(u32 frame_dt)
{
    ZoneScoped;

    if (!m_RT_Flags.is(flRT_Playing))
        return;
    if (!m_preset)
    {
        // "off": nothing to run, nothing to wait for.
        if (m_RT_Flags.is(flRT_DefferedStop))
            m_RT_Flags.set(flRT_Playing | flRT_DefferedStop, FALSE);
        vis.box.set(origin(), origin());
        vis.box.grow(EPS_L);
        vis.box.getsphere(vis.sphere.P, vis.sphere.R);
        return;
    }
    const float dt = std::min(float(frame_dt) * 0.001f, 0.1f);
    m_time += dt;
    m_since_play += dt;
    if (m_dying > 0.f)
        m_dying += dt;
    if (m_preset->blast)
    {
        if (m_blast_t < 0.f)
        {
            m_RT_Flags.set(flRT_Playing | flRT_DefferedStop, FALSE);
            return;
        }
        m_blast_t += dt;
        if (m_blast_t > m_preset->bl_duration)
        {
            m_blast_t = -1.f;
            m_RT_Flags.set(flRT_Playing | flRT_DefferedStop, FALSE);
            fluid_destroy();
            vis.box.set(origin(), origin());
            vis.box.grow(EPS_L);
            vis.box.getsphere(vis.sphere.P, vis.sphere.R);
            return;
        }
    }

    const auto& env = g_pGamePersistent->Environment();
    const Fvector base = flame_base();

    // The wind at the flame, refreshed a few times a second: a world query with a shelter test.
    m_wind_stamp += dt;
    if (m_wind_stamp > 0.25f)
    {
        m_wind_stamp = 0.f;
        m_wind_exposure = env.WindExposure(base);
        m_wind = env.WindAt(base, 0.75f);
        m_wind.mul(m_wind_exposure);
    }
    const float uh = wind_speed();
    if (uh > 0.05f)
        m_wdir.set(m_wind.x / uh, m_wind.z / uh);

    const float d2 = Device.vCameraPosition.distance_to_sqr(origin());
    if (g_pGameLevel && g_pGameLevel->bReady && !m_preset->blast)
        find_bed();
    //  Never while the level is still coming up: the frames the engine pumps through the
    //  loading screen are not worth a fluid step, and building the grid needs the level's
    //  collision model to be there in the first place.
    const bool ready = g_pGameLevel && g_pGameLevel->bReady && !Device.dwPrecacheFrame;
    //  As far as an effect is drawn at all (r__particle_dist), and a fifth further for a fire that holds a grid:
    //  building one means voxelising the level, and a player standing on the boundary should not pay for that
    //  twice a second.
    const float reach = (ps_r__particle_dist > 0 ? float(ps_r__particle_dist) : 1000.f) * (m_fluid ? 1.2f : 1.f);
    //  A fire that is going out keeps the grid it already has - that is where the flame it
    //  still has to burn out lives - but it never claims a new one.
    //  Only a fire drawn in the last few seconds: one behind a wall or out of the view would hold a grid that is never
    //  built (the grid is built where the effect renders).
    const bool seen = Device.fTimeGlobal - m_seen < 3.f;
    //  And one that has gone out for good gives its grid up, however long the last of its smoke hangs overhead.
    const bool spent = m_dying > 0.f && m_dying >= dying_end();
    const bool eligible = ready && d2 < reach * reach && !spent && (m_fluid || (m_dying <= 0.f && seen));
    //  Where there are more fires than grids the nearest hold them. A blast outranks a campfire, but by a factor
    //  rather than absolutely: something going off across the camp has no business taking the grid from the fire
    //  the player is standing at. A fire going out gives way first, and the fire holding a grid keeps it until
    //  another is a quarter nearer, so a grid does not hop back and forth between two fires.
    const float rank = (m_preset->blast ? d2 * 0.2f : (m_dying > 0.f ? d2 * 4.f : d2)) * (m_fluid ? 0.6f : 1.f);
    bool owned = false;
    {
        std::scoped_lock lock(g_fluid_lock);
        if (Device.dwFrame != g_fluid_frame)
        {
            g_fluid_frame = Device.dwFrame;
            if (!ready)
                g_level_up.store(-1.f, std::memory_order_relaxed);
            else if (g_level_up.load(std::memory_order_relaxed) < 0.f)
                g_level_up.store(Device.fTimeGlobal, std::memory_order_relaxed);
        }
        //  The claims stay sorted by rank, the grid count of them kept. This fire's own is made anew, and one whose
        //  fire has not made it for a second is dropped.
        const float now = Device.fTimeGlobal;
        const int cap = clampr(ps_r__fire_fluid_grids, 1, g_fluid_max);
        g_fluid_claim_n = int(std::remove_if(g_fluid_claims, g_fluid_claims + g_fluid_claim_n,
                                  [this, now](const SFluidClaim& c) {
                                      return c.fx == this || now - c.time > g_fluid_claim_life || now < c.time;
                                  }) - g_fluid_claims);
        g_fluid_claim_n = std::min(g_fluid_claim_n, cap);
        m_fluid_order = 0;
        if (eligible && (g_fluid_claim_n < cap || rank < g_fluid_claims[cap - 1].rank))
        {
            int i = std::min(g_fluid_claim_n, cap - 1);
            for (; i > 0 && g_fluid_claims[i - 1].rank > rank; --i)
                g_fluid_claims[i] = g_fluid_claims[i - 1];
            g_fluid_claims[i] = {this, rank, now};
            g_fluid_claim_n = std::min(g_fluid_claim_n + 1, cap);
            owned = true;
            //  The claims stand in the order of their ranks: the nearest first.
            m_fluid_order = i;
        }
    }
    m_fluid_wanted = eligible && owned;
    if (m_preset->blast)
    {
        //  A blast leaves rather than stops: over its last moments the whole volume thins out,
        //  so what is left of the cloud goes instead of being switched off.
        const float left = m_preset->bl_duration - m_blast_t;
        m_fluid_fade = m_fluid_wanted ? clampr(left / m_preset->bl_fade, 0.f, 1.f) : 0.f;
    }
    else
    {
        //  The volume comes in once its plume stands (a fire lit before the player's eyes: from its first flame) and
        //  goes the same way when the grid is given up. The last of a doused fire's smoke thins out with the effect
        //  instead of being cut off with it.
        const float warm = m_fluid_lit ? g_fluid_warmup_lit : g_fluid_warmup;
        float to = (m_fluid_wanted && m_fluid && m_fluid_time >= warm) ? 1.f : 0.f;
        if (m_dying > 0.f)
            to *= clampr((dying_end() - m_dying) / 2.5f, 0.f, 1.f);
        const float by = dt / 0.35f;
        m_fluid_fade = (m_fluid_fade < to) ? std::min(to, m_fluid_fade + by) : std::max(to, m_fluid_fade - by);
    }
    //  A grid nobody wants any more is given up here as well as in the draw: a fire left behind a wall or behind
    //  the player is not drawn, and would hold its grid for as long as it burns.
    if (m_fluid && !m_fluid_wanted && m_fluid_fade <= 0.f)
        fluid_destroy();

    // The box the grid stands in (the one it would stand in, while there is none).
    if (!m_fluid && !m_preset->blast)
        fluid_place(m_preset->fl_cell);
    const Fvector tip = fluid_plume_start();
    if (!m_preset->blast)
        update_smoke(dt, tip, m_fluid_fade > 0.5f);

    if (m_dying > dying_end() && m_puffs.empty())
    {
        m_RT_Flags.set(flRT_Playing | flRT_DefferedStop, FALSE);
        //  A fire that is over is not drawn any more, and the draw is where a grid is given up otherwise.
        fluid_destroy();
        return;
    }

    // Bounds: for a blast, the grid box it lives in; otherwise the box of the fire's own grid plus
    // every puff. Kept in the effect's own space, as the base class does (world unless the
    // parent transform is applied at render time).
    if (m_preset->blast)
    {
        Fvector c = origin();
        c.y += m_preset->bl_lift;
        vis.box.set(c, c);
        vis.box.grow(m_preset->bl_cell * 48.f);
        vis.box.getsphere(vis.sphere.P, vis.sphere.R);
        return;
    }
    Fbox box;
    {
        const float cell = m_fluid_cell;
        Fvector half;
        half.set(cell * float(FluidManager.GetTextureWidth()), cell * float(FluidManager.GetTextureHeight()),
            cell * float(FluidManager.GetTextureDepth()));
        half.mul(0.5f);
        half.max(Fvector{1.f, 1.5f, 1.f});
        Fvector lo, hi;
        lo.sub(m_fluid_centre, half);
        hi.add(m_fluid_centre, half);
        box.set(lo, hi);
        box.modify(base);
    }
    for (const SPuff& s : m_puffs)
    {
        const float r = s.r0 + 0.5f * std::max(s.pos.y - tip.y, 0.f) + 0.3f;
        Fvector lo, hi;
        lo.sub(s.pos, Fvector{r, r, r});
        hi.add(s.pos, Fvector{r, r, r});
        box.modify(lo);
        box.modify(hi);
    }
    if (m_RT_Flags.is(flRT_XFORM))
    {
        Fmatrix inv;
        inv.invert(m_XFORM);
        Fvector c, mn, mx;
        box.getcenter(c);
        inv.transform_tiny(c);
        Fvector half;
        box.getradius(half);
        const float rr = half.magnitude();
        mn.sub(c, Fvector{rr, rr, rr});
        mx.add(c, Fvector{rr, rr, rr});
        box.set(mn, mx);
    }
    vis.box.set(box);
    vis.box.getsphere(vis.sphere.P, vis.sphere.R);
}

void CDaFireEffect::render_smoke(CBackend& cmd_list)
{
    if (m_puffs.empty() || !shader)
        return;
    const SDaFirePreset& P = *m_preset;
    const auto& env = g_pGamePersistent->Environment();
    const Fvector tip = fluid_plume_start();
    const Fvector fire = flame_base();
    const Fvector& eye = Device.vCameraPosition;
    const float uh = wind_speed();
    const float bent = clampr(uh / 3.f, 0.f, 1.f);

    // Back to front within the plume; the graph already sorted the plume against the rest.
    xr_vector<std::pair<float, u32>> order;
    order.reserve(m_puffs.size());
    for (u32 i = 0; i < u32(m_puffs.size()); ++i)
        order.emplace_back(eye.distance_to_sqr(m_puffs[i].pos), i);
    std::sort(order.begin(), order.end(), [](const auto& l, const auto& r) { return l.first > r.first; });

    // Sky light on the albedo: a well-burning fire smokes light grey, a resinous one dark.
    const float albedo = 0.62f - 0.34f * P.smoke_grey;
    const Fvector4& hemi = env.CurrentEnv.hemi_color;
    const Fvector3& amb = env.CurrentEnv.ambient;
    const Fvector3 sky{(hemi.x * 0.55f + amb.x) * albedo, (hemi.y * 0.55f + amb.y) * albedo, (hemi.z * 0.55f + amb.z) * albedo};
    const Fvector3& sun = env.CurrentEnv.sun_color;
    Fvector to_sun = env.CurrentEnv.sun_dir;
    to_sun.invert();
    to_sun.normalize_safe();
    const float sun_r = to_sun.dotproduct(Device.vCameraRight);
    const float sun_u = to_sun.dotproduct(Device.vCameraTop);
    const float sun_f = -to_sun.dotproduct(Device.vCameraDirection);

    const u32 count = u32(order.size());
    u32 offset;
    SSmokeVertex* pv = static_cast<SSmokeVertex*>(RImplementation.Vertex.Lock(count * 4, geom->vb_stride, offset));
    for (const auto& [dsq, idx] : order)
    {
        const SPuff& s = m_puffs[idx];
        const float agen = s.age / s.life;
        const float zr = std::max(s.pos.y - tip.y, 0.f);
        // Radius: self-entrainment (0.12 z calm, 0.6 z bent over) plus ambient dispersion.
        Fvector rel;
        rel.sub(s.pos, tip);
        const float x_down = std::max(rel.x * m_wdir.x + rel.z * m_wdir.y, 0.f);
        const float r = s.r0 + (0.12f + 0.10f * bent) * zr + 0.05f * x_down;
        // Opacity: dilution as the puff grows, a fade-in over the first 0.3 s, the tail fade.
        float alpha = P.smoke_alpha * s.dens * powf(s.r0 / r, 1.2f);
        alpha *= clampr(s.age / 0.3f, 0.f, 1.f);
        const float tail = clampr((agen - 0.7f) / 0.3f, 0.f, 1.f);
        alpha *= 1.f - tail * tail * (3.f - 2.f * tail);
        // A puff at the eye would blank the view: fade out inside a metre.
        alpha *= clampr((_sqrt(dsq) - 0.4f) / 0.8f, 0.f, 1.f);
        if (alpha < 0.002f)
        {
            SSmokeVertex* pend = pv + 4;
            for (; pv != pend; ++pv)
            {
                pv->p = s.pos; pv->c = 0; pv->t.set(0.f, 0.f); pv->e.set(0.f, 0.f, 0.f, 0.f);
            }
            continue;
        }
        // Wood smoke is blue-grey, not the colour of the autumn sky it sits under: the sky
        // light's luminance tinted cool, cooler still the thinner the puff.
        const float lum = sky.x * 0.3f + sky.y * 0.59f + sky.z * 0.11f;
        const float thin = 0.45f + 0.35f * (1.f - clampr(alpha / 0.2f, 0.f, 1.f));
        Fvector3 col = sky;
        col.x += (lum * 0.92f - col.x) * thin;
        col.y += (lum * 0.98f - col.y) * thin;
        col.z += (lum * 1.12f - col.z) * thin;
        const float dfire = s.pos.distance_to_sqr(fire);
        const float glow = P.intensity * (m_dying > 0.f ? std::max(0.f, 1.f - m_dying) : 1.f) * 0.4f / (1.f + dfire * 0.6f);
        const u32 clr = color_rgba_f(clampr(col.x, 0.f, 1.f), clampr(col.y, 0.f, 1.f), clampr(col.z, 0.f, 1.f), alpha);
        const float sa = _sin(s.rot), ca = _cos(s.rot);
        Fvector right, top;
        right.set(Device.vCameraRight); right.mul(r);
        top.set(Device.vCameraTop); top.mul(r);
        Fvector rr, tt;
        rr.mul(right, ca); rr.mad(top, sa);
        tt.mul(top, ca); tt.mad(right, -sa);
        Fvector4 extra;
        extra.set(s.seed, agen, glow, r);
        fill_quad(pv, s.pos, rr, tt, clr, extra);
    }
    RImplementation.Vertex.Unlock(count * 4, geom->vb_stride);

    //  Its own pass, not whatever is bound: the grid's steps and its draw run just before and leave theirs behind.
    cmd_list.set_Element(shader->E[0]);
    cmd_list.set_c("da_smoke_sun", sun_r, sun_u, sun_f, 1.f);
    cmd_list.set_c("da_smoke_suncol", sun.x * albedo * 0.8f, sun.y * albedo * 0.8f, sun.z * albedo * 0.8f, m_time);
    cmd_list.set_xform_world(Fidentity);
    cmd_list.set_Geometry(geom);
    cmd_list.set_CullMode(CULL_NONE);
    cmd_list.Render(gvk::PT_TRIANGLELIST, offset, 0, count * 4, 0, count * 2);
    cmd_list.set_CullMode(CULL_CCW);
}

void CDaFireEffect::Render(CBackend& cmd_list, float, bool)
{
    if (!m_preset || !m_RT_Flags.is(flRT_Playing))
        return;
    // The same distance cut as the sprite effects (r__particle_dist), a fifth further for a fire that holds a grid:
    // as far as it keeps the grid (OnFrame).
    if (ps_r__particle_dist > 0)
    {
        const float lim = float(ps_r__particle_dist) * (m_fluid ? 1.2f : 1.f);
        if (Device.vCameraPosition.distance_to_sqr(origin()) > lim * lim)
            return;
    }
    m_seen = Device.fTimeGlobal;
    if (m_fluid_wanted && !m_fluid && g_fluid_built != Device.dwFrame)
    {
        fluid_create();
        if (m_fluid)
            g_fluid_built = Device.dwFrame;
    }
    else if (!m_fluid_wanted && m_fluid && m_fluid_fade <= 0.f)
        fluid_destroy(true);
    //  The volume is the fire: there is nothing to draw in its place.
    if (m_fluid)
        fluid_render(cmd_list, m_fluid_fade > 0.f);
    if (!m_preset->blast)
        render_smoke(cmd_list);
}
} // namespace xray::render::RENDER_NAMESPACE::PS
