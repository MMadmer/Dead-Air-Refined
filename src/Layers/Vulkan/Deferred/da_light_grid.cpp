// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "da_light_grid.h"
#include "da_light_grid_math.h"
#include "da_air_lamps.h"
#include "da_lamp_light.h"
#include "da_rt.h"
#include "Layers/Vulkan/Render/da_snow_gpu.h"
#include "Layers/Vulkan/Render/light.h"
#include "Layers/Vulkan/Render/Light_Package.h"
#include "Layers/Vulkan/Render/ResourceManager.h"
#include "xrCDB/ISpatial.h"
#include "xrEngine/IGame_Persistent.h"

namespace xray::render
{
namespace
{
// The outer level's half width: a lamp farther from the camera reaches none of its cells but in the corners.
constexpr float kGatherRadius = 0.5f * light_grid::kCellsX * light_grid::kCellSize[1];

// The levels of a frame without lamps: no point of the world lies in them.
constexpr float kNowhere = 1e30f;
const DaLightGridFrame g_no_light_grid = {
    0, 0, false, {kNowhere, kNowhere, kNowhere, 1.f}, {kNowhere, kNowhere, kNowhere, 1.f}};

struct LightGrid
{
    DaLightGridFrame frame;
    light_grid::Light records[light_grid::kMaxLights];
    u32 built = u32(-1); // the frame it is of
    da_snow_gpu::Compute bin;
    gvk::Buffer* lights{};
    gvk::Buffer* cells{};
    gvk::UnorderedAccessView* cells_uav{};
    ref_texture lights_named, cells_named;
    bool failed = false;
};
LightGrid g_light_grid;

void release_grid(LightGrid& g)
{
    for (ref_texture* named : {&g.lights_named, &g.cells_named})
    {
        if (*named)
            (*named)->surface_set(nullptr);
        *named = nullptr;
    }
    _RELEASE(g.cells_uav);
    _RELEASE(g.cells);
    _RELEASE(g.lights);
    g.bin.destroy();
    g.built = u32(-1);
}

bool make_structured(u32 stride, u32 count, u32 extra_bind, pcstr name, gvk::Buffer*& buffer, ref_texture& named)
{
    gvk::BufferDesc desc{};
    desc.ByteWidth = stride * count;
    desc.Usage = gvk::USAGE_DEFAULT;
    desc.BindFlags = gvk::BIND_SHADER_RESOURCE | extra_bind;
    desc.MiscFlags = gvk::RESOURCE_MISC_BUFFER_STRUCTURED;
    desc.StructureByteStride = stride;
    if (gvk::Failed(HW.pDevice->CreateBuffer(&desc, nullptr, &buffer)))
        return false;
    named = RImplementation.Resources->_CreateTexture(name);
    named->surface_set(buffer);
    return true;
}

bool grid_ready(LightGrid& g)
{
    if (g.failed)
        return false;
    if (g.cells_uav)
        return true;
    if (!make_structured(sizeof(light_grid::Light), light_grid::kMaxLights, 0, "$user$da_lights", g.lights, g.lights_named) ||
        !make_structured(sizeof(u32) * 4, light_grid::kLevels * light_grid::kCells * light_grid::kWords / 4,
            gvk::BIND_UNORDERED_ACCESS, "$user$da_light_grid", g.cells, g.cells_named) ||
        !g.bin.create("da_light_grid", {{"s_da_lights", "$user$da_lights"}}) ||
        gvk::Failed(HW.pDevice->CreateUnorderedAccessView(g.cells, nullptr, &g.cells_uav)))
    {
        Msg("! [light grid] its buffers or its shader could not be made: the particles, the water and the rays' hits take no lamps");
        release_grid(g);
        g.failed = true;
        return false;
    }
    return true;
}

struct Candidate
{
    const light* L; // or a light of an effect
    float weight;
    const EffectLight* of_effect = nullptr;
};

// What a lamp that lights the air was the frame before.
struct LampWas
{
    const light* L;
    Fvector position, direction;
    float brightness;
};
struct LampList
{
    float least_range{}, least_brightness{};
    float nearest{}; // the camera inside a lamp's sphere weighs it as from this share of its range
    float still_move{}, still_turn{}, still_light{}; // a lamp stands still within these

    void Read(const Tuning::Section& in)
    {
        in(least_range, "least_range", 0.f);
        in(least_brightness, "least_brightness", 0.f);
        in(nearest, "nearest", 0.01f);
        in(still_move, "still_move");
        in(still_turn, "still_turn");
        in(still_light, "still_light");
    }
};
const Tuning::Table<LampList> g_lamp_list{"engine_lamp_list"};

bool lamp_changed(const xr_vector<LampWas>& before, const LampWas& now)
{
    const LampList& list = *g_lamp_list;
    const auto was = std::lower_bound(before.begin(), before.end(), now.L,
        [](const LampWas& a, const light* L) { return std::less<>()(a.L, L); });
    return was == before.end() || was->L != now.L ||
        was->position.distance_to_sqr(now.position) > list.still_move * list.still_move ||
        was->direction.dotproduct(now.direction) < list.still_turn ||
        _abs(was->brightness - now.brightness) > list.still_light * std::max(was->brightness, now.brightness);
}

light_grid::Light make_grid_light(const light& L, bool seen)
{
    light_grid::Light out{};
    const float lod = L.get_LOD();
    const float reach = L.range * g_lamp_light->reach;
    out.pos.set(L.position.x, L.position.y, L.position.z, 1.f / (reach * reach));
    out.color.set(L.color.r * lod, L.color.g * lod, L.color.b * lod, 0.f);
    Fvector d = L.direction;
    d.normalize_safe();
    const bool spot = L.flags.type == IRender_Light::SPOT;
    out.dir.set(d.x, d.y, d.z, spot ? _cos(L.cone * .5f) : -2.f);
    const TorchBeam beam = L.torch_beam();
    out.info[0] = (spot ? light_grid::kSpot : 0) | (L.flags.bNeverDemote ? light_grid::kCarried : 0) |
        (beam != TorchBeam::none ? light_grid::kBeam : 0) | (beam == TorchBeam::wide ? light_grid::kBeamWide : 0) |
        (seen ? light_grid::kSeen : 0);
    const DaAirLamp air = da_air_lamp(L, true);
    const Fvector in_air{air.gain, air.inv_reach2, da_rt_lamp_fixture(L, !L.flags.bShadow)};
    std::memcpy(&out.info[1], &in_air, sizeof(in_air));
    return out;
}

light_grid::Light make_grid_light(const EffectLight& light)
{
    light_grid::Light out{};
    const float reach = light.range * g_lamp_light->reach;
    out.pos.set(light.place.x, light.place.y, light.place.z, 1.f / (reach * reach));
    out.color.set(light.color.x, light.color.y, light.color.z, 0.f);
    out.dir.set(0.f, -1.f, 0.f, -2.f);
    Fvector place = light.place;
    const DaAirLamp air = da_air_glow(light.range, light.volumetric);
    out.info[0] = RImplementation.ViewBase.testSphere_dirty(place, light.range) ? light_grid::kSeen : 0;
    const Fvector in_air{air.gain, air.inv_reach2, 0.f};
    std::memcpy(&out.info[1], &in_air, sizeof(in_air));
    return out;
}

class cl_da_light_grid : public R_draw_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, float(da_light_grid_frame().count), 0.f, 0.f, 0.f);
    }
} binder_da_light_grid;

class cl_da_light_grid_inner : public R_draw_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override { cmd_list.set_c(C, da_light_grid_frame().inner); }
} binder_da_light_grid_inner;

class cl_da_light_grid_outer : public R_draw_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override { cmd_list.set_c(C, da_light_grid_frame().outer); }
} binder_da_light_grid_outer;
} // namespace

const DaLightGridFrame& da_light_grid_frame()
{
    return g_light_grid.built == Device.dwFrame ? g_light_grid.frame : g_no_light_grid;
}

std::span<const light_grid::Light> da_light_grid_records()
{
    return {g_light_grid.records, da_light_grid_frame().count};
}

gvk::ShaderResourceView* da_light_grid_lights()
{
    return g_light_grid.lights_named ? g_light_grid.lights_named->get_SRView() : nullptr;
}

gvk::ShaderResourceView* da_light_grid_cells()
{
    return g_light_grid.cells_named ? g_light_grid.cells_named->get_SRView() : nullptr;
}

void da_light_grid_build(CBackend& cmd_list, const light_Package& seen)
{
    LightGrid& g = g_light_grid;
    if (!g_pGamePersistent || !grid_ready(g))
        return;

    // The lamps the main view lights; a point lamp's faces stand for it.
    static xr_vector<const light*> lit;
    lit.clear();
    for (const xr_vector<light*>* list : {&seen.v_point, &seen.v_spot, &seen.v_shadowed})
    {
        for (const light* L : *list)
            lit.push_back(L->omnipart_owner ? L->omnipart_owner : L);
    }
    std::sort(lit.begin(), lit.end(), std::less<>());

    // Every lamp round the camera, on the screen or not, by the light it gives the camera's surroundings (its brightness
    // over the distance to its sphere): the list keeps the strongest.
    static xr_vector<ISpatial*> around;
    static xr_vector<Candidate> candidates;
    candidates.clear();
    g_pGamePersistent->SpatialSpace.q_sphere(around, STYPE_LIGHTSOURCE, Device.vCameraPosition, kGatherRadius);
    for (ISpatial* spatial : around)
    {
        const light* L = static_cast<const light*>(spatial->dcast_Light());
        if (!L || !L->flags.bActive || L->range <= g_lamp_list->least_range ||
            (L->flags.type != IRender_Light::POINT && L->flags.type != IRender_Light::SPOT))
            continue;
        const float brightness = (0.2126f * L->color.r + 0.7152f * L->color.g + 0.0722f * L->color.b) * L->get_LOD();
        if (brightness <= g_lamp_list->least_brightness)
            continue;
        const float d = std::max(L->position.distance_to(Device.vCameraPosition) - L->range, g_lamp_list->nearest * L->range);
        candidates.push_back({L, brightness * L->range * L->range / (d * d)});
    }
    for (const EffectLight& light : RImplementation.Effects.Lights())
    {
        const float away = light.place.distance_to(Device.vCameraPosition);
        if (away > kGatherRadius + light.range)
            continue;
        const float d = std::max(away - light.range, g_lamp_list->nearest * light.range);
        candidates.push_back({nullptr, (0.2126f * light.color.x + 0.7152f * light.color.y + 0.0722f * light.color.z) * light.range * light.range / (d * d), &light});
    }
    static xr_vector<LampWas> before, now;
    before.swap(now);
    now.clear();
    if (candidates.empty())
        return;
    std::sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) {
        return a.weight != b.weight ? a.weight > b.weight : a.L != b.L ? std::less<>()(a.L, b.L) : std::less<>()(a.of_effect, b.of_effect);
    });

    DaLightGridFrame& f = g.frame;
    g.built = Device.dwFrame;
    f.changed = false;
    f.count = std::min(u32(candidates.size()), light_grid::kMaxLights);
    f.inner = light_grid::level_frame(Device.vCameraPosition, 0);
    f.outer = light_grid::level_frame(Device.vCameraPosition, 1);
    u32 glows = 0;
    for (u32 i = 0; i < f.count; ++i)
    {
        const light* L = candidates[i].L;
        light_grid::Light& r = g.records[i];
        if (candidates[i].of_effect)
        {
            r = make_grid_light(*candidates[i].of_effect);
            // It lives for moments: what the air showed of it the frame before says nothing.
            if (r.info[0] & light_grid::kSeen && r.info[1])
            {
                r.info[0] |= light_grid::kChanged;
                f.changed = true;
                ++glows;
            }
            continue;
        }
        r = make_grid_light(*L, std::binary_search(lit.begin(), lit.end(), L, std::less<>()));
        if (!(r.info[0] & light_grid::kSeen) || !r.info[1])
            continue;
        now.push_back({L, L->position, {r.dir.x, r.dir.y, r.dir.z}, r.color.x + r.color.y + r.color.z});
        if (lamp_changed(before, now.back()))
        {
            r.info[0] |= light_grid::kChanged;
            f.changed = true;
        }
    }
    f.air = u32(now.size()) + glows;
    std::sort(now.begin(), now.end(), [](const LampWas& a, const LampWas& b) { return std::less<>()(a.L, b.L); });

    const gvk::Box box{0, 0, 0, u32(f.count * sizeof(light_grid::Light)), 1, 1};
    HW.get_context(cmd_list.context_id)->UpdateSubresource(g.lights, 0, &box, g.records, 0, 0);
    da_snow_gpu::dispatch(cmd_list, g.bin, light_grid::kCellsX / 8, light_grid::kCellsY / 4,
        light_grid::kLevels * light_grid::kCellsZ / 8, {}, {g.cells_uav}, [] {});
}

void da_light_grid_register(CResourceManager& resources)
{
    resources.RegisterConstantSetup("da_light_grid", &binder_da_light_grid);
    resources.RegisterConstantSetup("da_light_grid_inner", &binder_da_light_grid_inner);
    resources.RegisterConstantSetup("da_light_grid_outer", &binder_da_light_grid_outer);
}

void da_light_grid_reset()
{
    release_grid(g_light_grid);
    g_light_grid.failed = false;
}
} // namespace xray::render
