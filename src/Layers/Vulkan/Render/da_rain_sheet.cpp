// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// da_rain_sheet.h. A class of what falls is thousands of numbers in 32 buckets, a bucket a speed and a share of the
// wind. A number stands in a window of the air round the camera and falls through it over and over: r3\da_rain_sheet.cs
// works its place out from the way its bucket has gone, so nothing is kept a drop, nothing is born by a ray, and the
// whole sheet turns with the wind at once.
#include "stdafx.h"
#include "da_rain_sheet.h"
#include "da_veg_internal.h"
#include "xrEngine/Environment.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/Rain.h"
#include "xrEngine/da_snow_field.h"

extern float ps_r__rain_len;
extern float ps_r__rain_width;
extern float ps_r__rain_bright;
extern float ps_r__rain_splash_bright;
extern int ps_r__rain_drops;
extern float ps_r__rain_radius;
extern float ps_r__rain_splash;
extern float ps_r__rain_splash_time;
extern int ps_r__rain_quality;

namespace xray::render
{
namespace
{
constexpr u32 kFallBuckets = 32; // (RS_BUCKETS)
enum FallClass : u32
{
    fallRain,
    fallFlake,
    fallBlown, // a wind over loose dry snow lifts it: low, nearly level streams of fine grains
    fallCrown,
    fallClasses
};
enum FallDraw : u32
{
    drawStreaks,
    drawFlakes,
    drawCrowns,
    drawCount
};
constexpr u32 kSheetQuads = 16384, kSheetCrowns = 4096; // rows of a section: what the view can hold of the fullest sheet

// A class's window round the eye, and how many metres of it a number of the class holds on the average: from where it
// was born down to the ground under the player's feet.
struct FallWindow
{
    float foot, height, column, filled;
};
constexpr FallWindow kFallWindow[fallClasses] = {
    {-10.f, 50.f, 40.f, 21.7f},
    {-10.f, 24.f, 14.f, 8.7f},
    {-3.f, 5.1f, 2.5f, 2.f},
    {-10.f, 0.f, 40.f, 0.f},
};
// Flakes keep to the inner share of the disc: past some eight metres one is under a pixel.
constexpr float kFlakeReach = 0.6f;

// The streaks are drawn several times faster than a drop falls: at nine metres a second one would not read as a streak.
constexpr float kStreakMin = 40.f, kStreakMax = 80.f, kStreakMean = 0.5f * (kStreakMin + kStreakMax);
// The rain's slant is the wind's over the real fall, capped where the sheet would read as a glitch; the drops scatter
// about it by three degrees.
constexpr float kRainSlant = deg2rad(45.f), kRainScatter = 0.0524f;
// A flake's fall, and that of the grains the wind lifted, metres a second: against a breeze both are a steep slant,
// capped where the sheet would lie flat.
constexpr float kFlakeFallMin = 0.6f, kFlakeFallMax = 1.5f, kFlakeSlant = deg2rad(75.f);
constexpr float kBlownFallMin = 0.15f, kBlownFallMax = 0.5f, kBlownSlant = deg2rad(86.f);

// A real crown is gone inside a tenth of a second: r__rain_splash_time trims between these. A drop is in the air for
// kDropLife on the average, and leaves a crown.
constexpr float kCrownMin = 0.06f, kCrownMax = 0.18f, kDropLife = 0.376f;

struct FallBucket
{
    float carried[2];
    float phase;
    s32 cycle;
    Fvector velocity;
    float spare;
};
static_assert(sizeof(FallBucket) == 32);

struct RainSheet
{
    ref_shader compute, draws;
    da_veg::GpuBuffer buckets, rows, args, mesh;
    gvk::Buffer* indices{};
    u32 mesh_indices{};
    // The backend wants a geometry; the vertex shaders read none of its stream.
    VertexStagingBuffer stub_vb;
    IndexStagingBuffer stub_ib;
    ref_geom geom;
    bool made{};

    // How far every bucket has gone: cycles of its class's window, metres over the ground.
    double fallen[fallClasses][kFallBuckets]{};
    double carried[fallClasses][kFallBuckets][2]{};
    u32 frame{u32(-1)}; // the one whose rows are ready
};
RainSheet g_sheet;

class CBlender_da_rain_compute : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: what falls, placed and culled"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override
    {
        IBlender::Compile(C);
        if (C.iElement > 0)
            return;
        C.r_ComputePass("da_rain_sheet");
        C.r_dx11Texture("s_rain_cover", r2_RT_smap_rain_cover);
        C.r_dx11Texture("s_da_snow_fine", "$user$da_snow_fine");
        C.r_dx11Texture("s_da_snow_level", "$user$da_snow_level");
        C.r_dx11Texture("s_water_field", r2_RT_water_field);
        C.r_dx11Texture("s_water_class", "$user$water_class");
        C.r_dx11Texture("s_wind_air", "$user$wind_air");
        C.r_dx11Sampler("smp_linear");
        C.r_End();
    }
};

class CBlender_da_rain_draw : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: what falls"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override
    {
        IBlender::Compile(C);
        switch (C.iElement)
        {
        case drawStreaks:
            C.r_Pass("da_rain", "da_rain", FALSE, TRUE, FALSE, TRUE, gvk::LEGACY_BLEND_SRCALPHA, gvk::LEGACY_BLEND_INVSRCALPHA);
            C.r_dx11Texture("s_base", "fx" DELIMITER "fx_rain");
            C.r_dx11Sampler("smp_base");
            break;
        case drawFlakes:
            C.r_Pass("da_rain_flake", "da_rain_flake", FALSE, TRUE, FALSE, TRUE, gvk::LEGACY_BLEND_SRCALPHA, gvk::LEGACY_BLEND_INVSRCALPHA);
            break;
        case drawCrowns:
            C.r_Pass("da_rain_splash", "da_rain_splash", FALSE, TRUE, FALSE, TRUE, gvk::LEGACY_BLEND_SRCALPHA, gvk::LEGACY_BLEND_INVSRCALPHA);
            C.r_dx11Texture("s_base", "fx" DELIMITER "fx_rainsplash1");
            C.r_dx11Sampler("smp_base");
            break;
        default: return;
        }
        C.r_CullMode(gvk::LEGACY_CULL_NONE);
        // (The soft fade reads the depth through gbuffer_load_data, which names the whole G-buffer.)
        C.r_dx11Texture("s_position", r2_RT_P);
        C.r_dx11Texture("s_diffuse", r2_RT_albedo);
        C.r_dx11Texture("s_normal", r2_RT_N);
        C.r_dx11Sampler("smp_nofilter");
        // The light of the vertex shaders (r3\da_particle_light.h).
        C.r_dx11Texture("s_froxel_cur", "$user$da_froxel_cur");
        C.r_dx11Texture("s_da_lights", "$user$da_lights");
        C.r_dx11Texture("s_da_light_grid", "$user$da_light_grid");
        C.r_dx11Texture("s_tonemap", r2_RT_luminance_cur);
        C.r_dx11Texture("env_s0", r2_T_envs0);
        C.r_dx11Texture("env_s1", r2_T_envs1);
        C.r_dx11Texture("s_da_lights", "$user$da_lights");
        C.r_dx11Texture("s_da_light_grid", "$user$da_light_grid");
        C.r_dx11Sampler("smp_rtlinear");
        C.r_End();
    }
};

// The crown's mesh, dm\rain.dm: a detail model's file, whose shader and texture names are passed over.
struct CrownMesh
{
    xr_vector<u8> vertices; // 20 bytes each: place, texture coordinates
    xr_vector<u16> indices;
};
CrownMesh read_crown()
{
    CrownMesh mesh;
    IReader* F = FS.r_open("$game_meshes$", "dm" DELIMITER "rain.dm");
    R_ASSERT3(F, "Can't open file.", "dm" DELIMITER "rain.dm");
    string256 name;
    F->r_stringZ(name, sizeof(name));
    F->r_stringZ(name, sizeof(name));
    F->advance(3 * sizeof(u32)); // flags, the scales of a detail object
    const u32 vertices = F->r_u32(), indices = F->r_u32();
    mesh.vertices.resize(F->whole(vertices, 20) * 20u);
    mesh.indices.resize(F->whole(indices, sizeof(u16)));
    F->r(mesh.vertices.data(), mesh.vertices.size());
    F->r(mesh.indices.data(), mesh.indices.size() * sizeof(u16));
    FS.r_close(F);
    return mesh;
}

// The fixed trait `k` of a bucket, 0..1: the first spreads the buckets evenly, the others shuffle them.
float bucket_trait(u32 bucket, u32 k)
{
    static constexpr u32 turn[] = {1, 11, 19, 27};
    const u32 row = (bucket * turn[k] + k * 7) % kFallBuckets;
    return (float(row) + 0.5f) / float(kFallBuckets);
}

// The bucket's velocity in this wind.
Fvector fall_velocity(u32 c, u32 bucket, const Fvector& wind)
{
    const float t0 = bucket_trait(bucket, 0), t1 = bucket_trait(bucket, 1);
    // What the wind gives a second, no more than leans the fall by the slant.
    const auto lean = [&wind](float share, float most)
    {
        Fvector2 v{wind.x * share, wind.z * share};
        const float ms = v.magnitude();
        return ms > most ? v.mul(most / ms) : v;
    };
    switch (c)
    {
    case fallFlake:
    {
        // A flake sinks at its own speed and moves with the whole wind.
        const float fall = std::lerp(kFlakeFallMin, kFlakeFallMax, t0);
        const Fvector2 v = lean(std::lerp(0.8f, 1.f, t1), fall * std::tan(kFlakeSlant));
        return {v.x, -fall, v.y};
    }
    case fallBlown:
    {
        const float fall = std::lerp(kBlownFallMin, kBlownFallMax, t0);
        const Fvector2 v = lean(std::lerp(0.8f, 1.1f, t1), fall * std::tan(kBlownSlant));
        return {v.x, -fall, v.y};
    }
    default:
    {
        const float speed = std::lerp(kStreakMin, kStreakMax, t0);
        const Fvector2 v = lean(speed * std::lerp(0.75f, 1.25f, t1) / da_rain::fall_ms, speed * _sin(kRainSlant));
        const float fall = _sqrt(std::max(speed * speed - v.x * v.x - v.y * v.y, 0.f));
        const float off = speed * kRainScatter * _sqrt(bucket_trait(bucket, 2)), turn = PI_MUL_2 * bucket_trait(bucket, 3);
        return {v.x + off * _cos(turn), -fall, v.y + off * _sin(turn)};
    }
    }
}

struct FallAmount
{
    u32 first[fallClasses]{}; // the numbers the classes end at
    float rain01{}, snow01{};
};
FallAmount amount_falling(float crown_life)
{
    const env::EnvironmentFrame& frame = env::frame();
    const float drift = da_rain_drift(), density = std::max(frame.weather.rain_density, 0.f);
    FallAmount r;
    // The rate and not the density says how much rain there is; the snow beside it has a rate of its own, and the sheet
    // is sized on the heavier.
    r.rain01 = clampr(powf(frame.precipitation.rain_mmh * (1.f / 25.f), 0.7f), 0.f, 1.f);
    r.snow01 = clampr(powf(std::max(frame.precipitation.snow_rate, drift), 0.7f), 0.f, 1.f);
    static constexpr float rung[] = {0.45f, 0.70f, 1.00f, 1.15f};
    const float all = float(std::max(ps_r__rain_drops, 1)) * (0.20f + 0.80f * std::max(r.rain01, r.snow01)) *
        rung[clampr(ps_r__rain_quality, 1, 4) - 1];
    const float blown = all * drift / std::max(drift + density, EPS_L);
    const float rain = (all - blown) * clampr(frame.precipitation.liquid, 0.f, 1.f);

    const float alive[fallClasses] = {rain, all - blown - rain, blown,
        rain * clampr(ps_r__rain_splash, 0.f, 1.f) * crown_life / kDropLife};
    u32 end = 0;
    for (u32 c = 0; c < fallClasses; ++c)
    {
        // The numbers fill the whole tile and the whole window; `alive` of them are in the disc and between the birth
        // and the ground.
        const float window = c == fallCrown ? 1.f : kFallWindow[c].height / kFallWindow[c].filled;
        end += u32(iFloor(alive[c] * window * (4.f / PI)));
        r.first[c] = end;
    }
    return r;
}

bool make_sheet_buffers(RainSheet& s)
{
    const CrownMesh crown = read_crown();
    s.mesh_indices = u32(crown.indices.size());
    xr_vector<u32> indices;
    indices.reserve(kSheetQuads * 6 + s.mesh_indices);
    for (u32 i = 0; i < kSheetQuads; ++i)
        for (const u32 corner : {0u, 1u, 2u, 3u, 2u, 1u})
            indices.push_back(i * 4 + corner);
    indices.insert(indices.end(), crown.indices.begin(), crown.indices.end());

    gvk::BufferDesc desc{};
    desc.ByteWidth = u32(indices.size() * sizeof(u32));
    desc.Usage = gvk::USAGE_DEFAULT;
    desc.BindFlags = gvk::BIND_INDEX_BUFFER;
    gvk::SubresourceData data{};
    data.pSysMem = indices.data();
    if (FAILED(HW.pDevice->CreateBuffer(&desc, &data, &s.indices)))
        return false;
    s.indices->SetDebugName("rain sheet indices");
    return da_veg::make_buffer(s.buckets, fallClasses * kFallBuckets * sizeof(FallBucket), nullptr, false, true, 0, "rain sheet buckets") &&
        da_veg::make_buffer(s.rows, (drawCrowns * kSheetQuads + kSheetCrowns) * 32, nullptr, true, true, 0, "rain sheet rows") &&
        da_veg::make_buffer(s.args, drawCount * 20, nullptr, true, false, gvk::RESOURCE_MISC_DRAWINDIRECT_ARGS, "rain sheet draws") &&
        da_veg::make_buffer(s.mesh, u32(crown.vertices.size()), crown.vertices.data(), false, true, 0, "rain crown");
}
} // namespace

void da_rain_sheet_create()
{
    RainSheet& s = g_sheet;
    if (s.made)
        return;
    static CBlender_da_rain_compute compute;
    static CBlender_da_rain_draw draws;
    s.compute.create(&compute, "r2" DELIMITER "da_rain_sheet");
    s.draws.create(&draws, "r2" DELIMITER "da_rain");
    static const VertexElement decl[] = {{0, 0, gvk::DECLTYPE_FLOAT1, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_POSITION, 0}, gvk::DECL_END()};
    constexpr u32 stub_bytes = kSheetQuads * 4 * sizeof(float);
    s.stub_vb.Create(stub_bytes);
    ZeroMemory(s.stub_vb.Map(), stub_bytes);
    s.stub_vb.Unmap(true);
    s.stub_ib.Create(16);
    ZeroMemory(s.stub_ib.Map(), 16);
    s.stub_ib.Unmap(true);
    s.geom.create(decl, s.stub_vb, s.stub_ib);
    s.made = s.compute->E[0] && s.draws->E[drawStreaks] && s.draws->E[drawFlakes] && s.draws->E[drawCrowns] && make_sheet_buffers(s);
    if (!s.made)
    {
        Msg("! [rain] the sheet could not be made: neither rain nor snow is drawn");
        da_rain_sheet_destroy();
    }
}

void da_rain_sheet_destroy()
{
    RainSheet& s = g_sheet;
    s.made = false;
    s.compute.destroy();
    s.draws.destroy();
    s.geom.destroy();
    s.stub_vb.Release();
    s.stub_ib.Release();
    _RELEASE(s.indices);
    s.buckets.release();
    s.rows.release();
    s.args.release();
    s.mesh.release();
}

bool da_rain_sheet_falls()
{
    return g_sheet.made && g_pWorld && std::max(env::frame().weather.rain_density, da_rain_drift()) >= EPS_L;
}

float da_rain_sheet_reach() { return ps_r__rain_radius + 20.f; }

void da_rain_sheet_run(CBackend& cmd)
{
    RainSheet& s = g_sheet;
    const auto& square = RImplementation.r_rain.square;
    if (!da_rain_sheet_falls() || !square.laid)
        return;

    const Fvector& eye = Device.vCameraPosition;
    const float dt = std::max(Device.fTimeDelta, 0.f), R = ps_r__rain_radius;
    const float crown_life = clampr(ps_r__rain_splash_time, kCrownMin, kCrownMax);
    const float side[fallClasses] = {2.f * R, 2.f * R * kFlakeReach, 2.f * R, 2.f * R};
    const FallAmount amount = amount_falling(crown_life);

    // The whole sheet leans by the weather's wind at the eye: the gusts are tens of metres wide and the sheet is thirty.
    // What a local source does is the affair of the drops in its reach (da_wind_air.h).
    const Fvector wind = env::frame().wind.BreezeAt(eye, 6.f);
    FallBucket buckets[fallClasses][kFallBuckets];
    for (u32 c = 0; c < fallClasses; ++c)
        for (u32 b = 0; b < kFallBuckets; ++b)
        {
            FallBucket& row = buckets[c][b];
            row.velocity = fall_velocity(c, b, wind);
            row.spare = 0.f;
            double& fallen = s.fallen[c][b];
            fallen += c == fallCrown ? dt / (crown_life * std::lerp(0.85f, 1.2f, bucket_trait(b, 1))) : -row.velocity.y * dt / kFallWindow[c].height;
            const double whole = std::floor(fallen);
            row.phase = float(fallen - whole);
            row.cycle = s32(s64(whole) & 0x3fffffff);
            for (u32 axis = 0; axis < 2; ++axis)
            {
                double& way = s.carried[c][b][axis];
                way += (axis ? row.velocity.z : row.velocity.x) * dt;
                row.carried[axis] = float(way - std::floor(way / side[c]) * side[c]);
            }
        }

    gvk::Context* ctx = HW.get_context(cmd.context_id);
    const u32 args[drawCount][5] = {{0, 1, 0, 0, 0}, {0, 1, 0, 0, 0}, {s.mesh_indices, 0, kSheetQuads * 6, 0, 0}};
    const gvk::Box abox{0, 0, 0, sizeof(args), 1, 1}, bbox{0, 0, 0, sizeof(buckets), 1, 1};
    ctx->UpdateSubresource(s.args.buf, 0, &abox, args, 0, 0);
    ctx->UpdateSubresource(s.buckets.buf, 0, &bbox, buckets, 0, 0);

    SPass& S = *s.compute->E[0]->passes[0];
    cmd.set_States(S.state);
    cmd.set_CS(S.cs);
    cmd.set_Constants(S.constants);
    if (S.T)
        cmd.set_Textures(S.T);
    cmd.set_c("da_rs_eye", eye.x, eye.y, eye.z, R);
    cmd.set_c("da_rs_first", float(amount.first[0]), float(amount.first[1]), float(amount.first[2]), float(amount.first[3]));
    for (u32 c = 0; c < fallClasses; ++c)
        cmd.set_ca("da_rs_class", c, kFallWindow[c].foot, kFallWindow[c].height, side[c], kFallWindow[c].column);
    // A drop is as visible in a drizzle as in a storm: what changes is how many there are.
    cmd.set_c("da_rs_look", ps_r__rain_len / kStreakMean, 0.55f + 0.45f * amount.rain01, 0.65f + 0.35f * amount.snow01,
        0.5f + 0.5f * amount.rain01);
    cmd.set_c("da_rs_room", float(kSheetQuads), float(kSheetCrowns), Device.fTimeGlobal, 1.f / da_rain::fall_ms);
    CFrustum view;
    view.CreateFromMatrix(Device.mFullTransform, FRUSTUM_P_LRTB + FRUSTUM_P_FAR);
    for (u32 i = 0; i < 6; ++i)
    {
        if (i < view.p_count)
            cmd.set_ca("da_rs_planes", i, view.planes[i].n.x, view.planes[i].n.y, view.planes[i].n.z, view.planes[i].d);
        else
            cmd.set_ca("da_rs_planes", i, 0.f, 0.f, 0.f, -1e30f);
    }
    const float texels = float(RImplementation.o.rain_smapsize);
    cmd.set_c("da_rs_map", square.middle.x, square.middle.z, 0.5f / square.half, square.middle.y + render_rain::above);
    cmd.set_c("da_rs_map2", texels, render_rain::depth, 2.f * square.half / texels, 0.f);
    cmd.SRVSManager.SetCSResource(0, s.buckets.srv);
    gvk::UnorderedAccessView *uavs[2]{s.args.uav, s.rows.uav}, *none[2]{};
    const UINT initial[2]{~0u, ~0u};
    ctx->CSSetUnorderedAccessViews(0, 2, uavs, initial);
    cmd.Compute((amount.first[fallCrown] + 63) / 64, 1, 1);
    ctx->CSSetUnorderedAccessViews(0, 2, none, initial);
    cmd.SRVSManager.SetCSResource(0, nullptr);
    cmd.SRVSManager.Apply(cmd.context_id);
    cmd.clear_CS_resources();
    s.frame = Device.dwFrame;
}

void da_rain_sheet_draw(CBackend& cmd)
{
    RainSheet& s = g_sheet;
    if (!s.made || s.frame != Device.dwFrame)
        return;
    gvk::Context* ctx = HW.get_context(cmd.context_id);
    const Fvector3& tint = env::frame().weather.rain_color;
    // The weathers paint the drops a dark grey-brown, and real rain catches the sky: it reads lighter than what is
    // behind it, and a flake lighter still. A crown lies in the shade of the wet ground and has a brightness of its own.
    const float bright[drawCount] = {ps_r__rain_bright, ps_r__rain_bright * 1.15f, ps_r__rain_splash_bright};
    cmd.set_xform_world(Fidentity);
    for (u32 d = 0; d < drawCount; ++d)
    {
        cmd.set_Element(s.draws->E[d]);
        cmd.set_c("da_rs_draw", float(d * kSheetQuads), ps_r__rain_width, 0.f, 0.f);
        cmd.set_c("da_rs_tint", std::min(tint.x * bright[d], 1.f), std::min(tint.y * bright[d], 1.f), std::min(tint.z * bright[d], 1.f), 0.f);
        if (d == drawFlakes)
        {
            cmd.set_c("da_rs_right", Device.vCameraRight.x, Device.vCameraRight.y, Device.vCameraRight.z, 0.f);
            cmd.set_c("da_rs_top", Device.vCameraTop.x, Device.vCameraTop.y, Device.vCameraTop.z, 0.f);
        }
        cmd.SRVSManager.SetVSResource(0, s.rows.srv);
        if (d == drawCrowns)
            cmd.SRVSManager.SetVSResource(1, s.mesh.srv);
        cmd.set_Geometry(s.geom);
        ctx->IASetIndexBuffer(s.indices, gvk::FORMAT_R32_UINT, 0);
        cmd.RenderIndirect(s.args.buf, d * 20, 1);
    }
    for (const u32 slot : {0u, 1u})
        cmd.SRVSManager.SetVSResource(slot, nullptr);
    cmd.SRVSManager.Apply(cmd.context_id);
}
} // namespace xray::render
