// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// da_rain_sheet.h. A class of what falls is thousands of numbers in 32 buckets, a bucket a speed and a share of the
// wind. A number stands in a window of the air round the camera and falls through it over and over: r3\da_rain_sheet.cs
// works its place out from the way its bucket has gone, so nothing is kept a drop, nothing is born by a ray, and the
// whole sheet turns with the wind at once. It leaves plain vertices, which the scripts effects\rain, effects\rain_flake and
// effects\rain_splash draw, the game's own or a mod's.
#include "stdafx.h"
#include "da_rain_sheet.h"
#include "da_veg_internal.h"
#include "xrCore/Tuning.h"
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
constexpr u32 kSheetQuads = 16384, kSheetCrowns = 4096; // shapes of a section: what the view can hold of the fullest sheet

// configs\engine\rain_sheet.ltx
struct Fall
{
    float full_rain, growth, least, wind_height, beyond;
    std::array<float, 4> by_quality;
    // The rain's slant is the wind's over the real fall, capped where the sheet would read as a glitch; the drops scatter
    // about it. Against a breeze flakes and the grains the wind lifted are a steep slant, capped where the sheet would lie
    // flat.
    Fvector2 streak_speed, streak_wind, flake_speed, flake_wind, blown_speed, blown_wind;
    float streak_slant, streak_scatter, flake_slant, blown_slant;
    float flake_reach, flake_bright;
    Fvector2 streak_seen, flake_seen, crown_seen;
    // r__rain_splash_time trims between these. A drop is in the air for `drop_life` and leaves a crown.
    Fvector2 crown_life, crown_life_spread;
    float drop_life;

    void Read(const Tuning::Section& in)
    {
        in(full_rain, "full_rain", 0.001f);
        in(growth, "growth");
        in(least, "least", 0.f, 1.f);
        in(by_quality, "by_quality");
        in(wind_height, "wind_height");
        in(beyond, "beyond");
        in(streak_speed, "streak_speed", 1.f, 1000.f);
        in(streak_wind, "streak_wind");
        in(streak_slant, "streak_slant", 0.f, 89.f);
        in(streak_scatter, "streak_scatter");
        in(flake_speed, "flake_speed");
        in(flake_wind, "flake_wind");
        in(flake_slant, "flake_slant", 0.f, 89.f);
        in(flake_reach, "flake_reach", 0.01f, 1.f);
        in(blown_speed, "blown_speed");
        in(blown_wind, "blown_wind");
        in(blown_slant, "blown_slant", 0.f, 89.f);
        in(streak_seen, "streak_seen");
        in(flake_seen, "flake_seen");
        in(crown_seen, "crown_seen");
        in(flake_bright, "flake_bright");
        in(crown_life, "crown_life", 0.001f, 10.f);
        in(crown_life_spread, "crown_life_spread", 0.001f, 1000.f);
        in(drop_life, "drop_life", 0.001f);
    }

    float streak_mean() const { return 0.5f * (streak_speed.x + streak_speed.y); }
};
const Tuning::Table<Fall> g_fall{"engine_rain_sheet"};

// A class's window round the eye, and how many metres of it a number of the class holds on the average: from where it
// was born down to the ground under the player's feet. (Crowns stand on what they struck.)
struct FallWindows
{
    std::array<float, fallClasses> foot, born_over;
    std::array<float, fallCrown> height, held;

    void Read(const Tuning::Section& in)
    {
        in(foot, "foot");
        in(height, "height", 0.1f, 1000.f);
        in(held, "held", 0.1f, 1000.f);
        in(born_over, "born_over");
    }
};
const Tuning::Table<FallWindows> g_windows{"engine_rain_sheet_air"};

// What each of them is drawn with, the texture it is given: scripts, for a mod to bring its own (MODDING.md, "Mod shaders on
// the Vulkan renderer"). Their vertices are FVF::LIT, whatever shader reads them.
struct FallDrawn
{
    std::array<shared_str, drawCount> scripts, textures;
    shared_str crown_mesh;

    void Read(const Tuning::Section& in)
    {
        in(scripts, "scripts");
        in(textures, "textures");
        in(crown_mesh, "crown_mesh");
    }
};
const Tuning::Table<FallDrawn> g_drawn{"engine_rain_sheet_drawn"};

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
    ref_shader compute, draws[drawCount];
    da_veg::GpuBuffer buckets, vertices, args, mesh;
    gvk::Buffer* indices{};
    u32 mesh_vertices{}, mesh_indices{};
    // A geometry's indices are of 16 bits: the sheet's own, of 32, are bound over these.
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
        C.r_Texture("s_rain_cover", r2_RT_smap_rain_cover);
        C.r_Texture("s_da_snow_fine", "$user$da_snow_fine");
        C.r_Texture("s_da_snow_level", "$user$da_snow_level");
        C.r_Texture("s_water_field", r2_RT_water_field);
        C.r_Texture("s_water_class", "$user$water_class");
        C.r_Texture("s_wind_air", "$user$wind_air");
        C.r_SamplerState("smp_linear");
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
    IReader* F = FS.r_open("$game_meshes$", g_drawn->crown_mesh.c_str());
    R_ASSERT3(F, "Can't open file.", g_drawn->crown_mesh.c_str());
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
    const Fall& law = *g_fall;
    const auto between = [](const Fvector2& pair, float at) { return std::lerp(pair.x, pair.y, at); };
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
        const float fall = between(law.flake_speed, t0);
        const Fvector2 v = lean(between(law.flake_wind, t1), fall * std::tan(deg2rad(law.flake_slant)));
        return {v.x, -fall, v.y};
    }
    case fallBlown:
    {
        const float fall = between(law.blown_speed, t0);
        const Fvector2 v = lean(between(law.blown_wind, t1), fall * std::tan(deg2rad(law.blown_slant)));
        return {v.x, -fall, v.y};
    }
    default:
    {
        const float speed = between(law.streak_speed, t0);
        const Fvector2 v = lean(speed * between(law.streak_wind, t1) / da_rain::g_rain->fall_ms, speed * _sin(deg2rad(law.streak_slant)));
        const float fall = _sqrt(std::max(speed * speed - v.x * v.x - v.y * v.y, 0.f));
        const float off = speed * law.streak_scatter * _sqrt(bucket_trait(bucket, 2)), turn = PI_MUL_2 * bucket_trait(bucket, 3);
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
    const Fall& law = *g_fall;
    FallAmount r;
    // The rate and not the density says how much rain there is; the snow beside it has a rate of its own, and the sheet
    // is sized on the heavier.
    r.rain01 = clampr(powf(frame.precipitation.rain_mmh * (1.f / law.full_rain), law.growth), 0.f, 1.f);
    r.snow01 = clampr(powf(std::max(frame.precipitation.snow_rate, drift), law.growth), 0.f, 1.f);
    const float all = float(std::max(ps_r__rain_drops, 1)) * (law.least + (1.f - law.least) * std::max(r.rain01, r.snow01)) *
        law.by_quality[clampr(ps_r__rain_quality, 1, 4) - 1];
    const float blown = all * drift / std::max(drift + density, EPS_L);
    const float rain = (all - blown) * clampr(frame.precipitation.liquid, 0.f, 1.f);

    const float alive[fallClasses] = {rain, all - blown - rain, blown,
        rain * clampr(ps_r__rain_splash, 0.f, 1.f) * crown_life / law.drop_life};
    u32 end = 0;
    for (u32 c = 0; c < fallClasses; ++c)
    {
        // The numbers fill the whole tile and the whole window; `alive` of them are in the disc and between the birth
        // and the ground.
        const float window = c == fallCrown ? 1.f : g_windows->height[c] / g_windows->held[c];
        end += u32(iFloor(alive[c] * window * (4.f / PI)));
        r.first[c] = end;
    }
    return r;
}

bool make_sheet_buffers(RainSheet& s)
{
    const CrownMesh crown = read_crown();
    s.mesh_vertices = u32(crown.vertices.size()) / 20;
    s.mesh_indices = u32(crown.indices.size());
    // The quads of a section, then the crowns of theirs: an indirect draw brings its section's first vertex.
    xr_vector<u32> indices;
    indices.reserve(kSheetQuads * 6 + kSheetCrowns * s.mesh_indices);
    for (u32 i = 0; i < kSheetQuads; ++i)
        for (const u32 corner : {0u, 1u, 2u, 3u, 2u, 1u})
            indices.push_back(i * 4 + corner);
    for (u32 i = 0; i < kSheetCrowns; ++i)
        for (const u16 index : crown.indices)
            indices.push_back(i * s.mesh_vertices + index);

    gvk::BufferDesc desc{};
    desc.ByteWidth = u32(indices.size() * sizeof(u32));
    desc.Usage = gvk::USAGE_DEFAULT;
    desc.BindFlags = gvk::BIND_INDEX_BUFFER;
    gvk::SubresourceData data{};
    data.pSysMem = indices.data();
    if (gvk::Failed(HW.pDevice->CreateBuffer(&desc, &data, &s.indices)))
        return false;
    s.indices->SetDebugName("rain sheet indices");
    const u32 vertices = drawCrowns * kSheetQuads * 4 + kSheetCrowns * s.mesh_vertices;
    return da_veg::make_buffer(s.buckets, fallClasses * kFallBuckets * sizeof(FallBucket), nullptr, false, true, 0, "rain sheet buckets") &&
        da_veg::make_buffer(s.vertices, vertices * sizeof(FVF::LIT), nullptr, true, false, 0, "rain sheet vertices", gvk::BIND_VERTEX_BUFFER) &&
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
    s.compute.create(&compute, "r2" DELIMITER "da_rain_sheet");
    s.made = s.compute->E[0] && make_sheet_buffers(s);
    for (u32 d = 0; d < drawCount && s.made; ++d)
    {
        s.draws[d].create(g_drawn->scripts[d].c_str(), g_drawn->textures[d].c_str());
        s.made = s.draws[d] && s.draws[d]->E[0];
    }
    if (s.made)
    {
        s.stub_ib.Create(16);
        memset(s.stub_ib.Map(), 0, 16);
        s.stub_ib.Unmap(true);
        s.geom.create(FVF::F_LIT, s.vertices.buf, s.stub_ib);
    }
    else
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
    for (ref_shader& draw : s.draws)
        draw.destroy();
    s.geom.destroy();
    s.stub_ib.Release();
    _RELEASE(s.indices);
    s.buckets.release();
    s.vertices.release();
    s.args.release();
    s.mesh.release();
}

bool da_rain_sheet_falls()
{
    return g_sheet.made && g_pWorld && std::max(env::frame().weather.rain_density, da_rain_drift()) >= EPS_L;
}

float da_rain_sheet_reach() { return ps_r__rain_radius + g_fall->beyond; }

void da_rain_sheet_run(CBackend& cmd)
{
    RainSheet& s = g_sheet;
    const auto& square = RImplementation.r_rain.square;
    if (!da_rain_sheet_falls() || !square.laid)
        return;

    const Fvector& eye = Device.vCameraPosition;
    const Fall& law = *g_fall;
    const FallWindows& windows = *g_windows;
    const float dt = std::max(Device.fTimeDelta, 0.f), R = ps_r__rain_radius;
    const float crown_life = clampr(ps_r__rain_splash_time, law.crown_life.x, law.crown_life.y);
    const float side[fallClasses] = {2.f * R, 2.f * R * law.flake_reach, 2.f * R, 2.f * R};
    const FallAmount amount = amount_falling(s.mesh_indices ? crown_life : 0.f); // (an empty mesh has no crowns)

    // The whole sheet leans by the weather's wind at the eye: the gusts are tens of metres wide and the sheet is thirty.
    // What a local source does is the affair of the drops in its reach (da_wind_air.h).
    const Fvector wind = env::frame().wind.BreezeAt(eye, law.wind_height);
    FallBucket buckets[fallClasses][kFallBuckets];
    for (u32 c = 0; c < fallClasses; ++c)
        for (u32 b = 0; b < kFallBuckets; ++b)
        {
            FallBucket& row = buckets[c][b];
            row.velocity = fall_velocity(c, b, wind);
            row.spare = 0.f;
            double& fallen = s.fallen[c][b];
            fallen += c == fallCrown ?
                dt / (crown_life * std::lerp(law.crown_life_spread.x, law.crown_life_spread.y, bucket_trait(b, 1))) :
                -row.velocity.y * dt / windows.height[c];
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
    // Indices, instances, the first index, the vertex it counts from, the first instance.
    const u32 args[drawCount][5] = {{0, 1, 0, 0, 0}, {0, 1, 0, kSheetQuads * 4, 0}, {0, 1, kSheetQuads * 6, kSheetQuads * 8, 0}};
    const gvk::Box abox{0, 0, 0, sizeof(args), 1, 1}, bbox{0, 0, 0, sizeof(buckets), 1, 1};
    ctx->UpdateSubresource(s.args.buf, 0, &abox, args, 0, 0);
    ctx->UpdateSubresource(s.buckets.buf, 0, &bbox, buckets, 0, 0);

    cmd.set_Shader(s.compute);
    cmd.set_c("da_rs_eye", eye.x, eye.y, eye.z, R);
    cmd.set_c("da_rs_first", float(amount.first[0]), float(amount.first[1]), float(amount.first[2]), float(amount.first[3]));
    for (u32 c = 0; c < fallClasses; ++c)
        cmd.set_ca("da_rs_class", c, windows.foot[c], c == fallCrown ? 0.f : windows.height[c], side[c], windows.born_over[c]);
    // A drop is as visible in a drizzle as in a storm: what changes is how many there are.
    cmd.set_c("da_rs_look", ps_r__rain_len / law.streak_mean(), law.streak_seen.x + law.streak_seen.y * amount.rain01,
        law.flake_seen.x + law.flake_seen.y * amount.snow01, law.crown_seen.x + law.crown_seen.y * amount.rain01);
    cmd.set_c("da_rs_room", float(kSheetQuads), float(kSheetCrowns), Device.fTimeGlobal, 1.f / da_rain::g_rain->fall_ms);
    CFrustum view;
    view.CreateFromMatrix(Device.mFullTransform, FRUSTUM_P_LRTB + FRUSTUM_P_FAR);
    for (u32 i = 0; i < 6; ++i)
    {
        if (i < view.p_count)
            cmd.set_ca("da_rs_planes", i, view.planes[i].n.x, view.planes[i].n.y, view.planes[i].n.z, view.planes[i].d);
        else
            cmd.set_ca("da_rs_planes", i, 0.f, 0.f, 0.f, -1e30f);
    }
    const Fvector &right = Device.vCameraRight, &top = Device.vCameraTop;
    cmd.set_c("da_rs_right", right.x, right.y, right.z, ps_r__rain_width);
    cmd.set_c("da_rs_top", top.x, top.y, top.z, 0.f);
    cmd.set_c("da_rs_crown", float(s.mesh_vertices), float(s.mesh_indices), 0.f, 0.f);
    // The weathers paint the drops a dark grey-brown, and real rain catches the sky: it reads lighter than what is
    // behind it, and a flake lighter still. A crown lies in the shade of the wet ground and has a brightness of its own.
    const Fvector3& tint = env::frame().weather.rain_color;
    const float bright[drawCount] = {ps_r__rain_bright, ps_r__rain_bright * law.flake_bright, ps_r__rain_splash_bright};
    for (u32 d = 0; d < drawCount; ++d)
        cmd.set_ca("da_rs_tint", d, tint.x * bright[d], tint.y * bright[d], tint.z * bright[d], 0.f);
    const float texels = float(RImplementation.o.rain_smapsize);
    cmd.set_c("da_rs_map", square.middle.x, square.middle.z, 0.5f / square.half, square.middle.y + g_sky_map_rain->above);
    cmd.set_c("da_rs_map2", texels, g_sky_map_rain->depth, 2.f * square.half / texels, 0.f);
    cmd.set_Resource(gvk::Stage::CS, 0, s.buckets.srv);
    cmd.set_Resource(gvk::Stage::CS, 1, s.mesh.srv);
    gvk::UnorderedAccessView *uavs[2]{s.args.uav, s.vertices.uav}, *none[2]{};
    const u32 initial[2]{~0u, ~0u};
    ctx->CSSetUnorderedAccessViews(0, 2, uavs, initial);
    cmd.Compute((amount.first[fallCrown] + 63) / 64, 1, 1);
    ctx->CSSetUnorderedAccessViews(0, 2, none, initial);
    s.frame = Device.dwFrame;
}

void da_rain_sheet_draw(CBackend& cmd)
{
    RainSheet& s = g_sheet;
    if (!s.made || s.frame != Device.dwFrame)
        return;
    gvk::Context* ctx = HW.get_context(cmd.context_id);
    cmd.set_xform_world(Fidentity);
    for (u32 d = 0; d < drawCount; ++d)
    {
        cmd.set_Shader(s.draws[d]);
        cmd.set_CullMode(CULL_NONE);
        cmd.set_Geometry(s.geom);
        ctx->IASetIndexBuffer(s.indices, gvk::FORMAT_R32_UINT, 0);
        cmd.RenderIndirect(s.args.buf, d * 20, 1);
    }
    cmd.set_CullMode(CULL_CCW);
}
} // namespace xray::render
