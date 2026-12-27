// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The local lamps as instanced volumes (da_light_volumes.h). The records follow the stock accumulation's constants
// (accum_spot, accum_point): the view-space position and falloff, the colour with the lamp's LOD, the shadow map and
// projector transforms of its atlas rect, and the volume's own transform (light::xform_calc).

#include "stdafx.h"

#include "da_light_volumes.h"
#include "da_air_lamps.h"
#include "da_vrs.h"
#include "da_retro_draw.h"
#include "da_rt.h"
#include "Layers/Vulkan/Render/da_temporal.h"
#include "Layers/Vulkan/Render/du_cone.h"
#include "Layers/Vulkan/Render/du_sphere.h"
#include "Layers/Vulkan/Render/du_sphere_part.h"
#include "Layers/Vulkan/Render/light.h"
#include "Layers/Vulkan/Backend/GpuTimers.h"

namespace xray::render
{
namespace
{
constexpr u32 kMaxLights = 2048; // records per frame, a bit each in da_froxel_lamps.cs
constexpr u32 kProjectorSlots = 11; // t18..t28 (da_light_volume.ps)
constexpr u32 kRtMasks = 1; // t29: the ray traced lamps' visibility (an array, four lamps a slice)
constexpr u32 kFirstSlot = 16; // t16: the records

constexpr u32 kPoint = 0, kSpot = 1, kFace = 2, kTypes = 3;
constexpr u32 kShadow = 1, kLmapXform = 2, kLmapShadow = 4, kEnabled = 8, kShadowRt = 16, kBeam = 32, kBeamWide = 64, kFalloff = 128;

// r3\da_light_volumes.h, float4 by float4.
struct DaLvLight
{
    Fvector4 pos;
    Fvector4 color;
    Fvector4 dir; // x: with kFalloff, by how much the light's falloff is steeper
    u32 info[4]; // type | face << 4, flags, ray traced mask slot, projector slot
    Fvector4 shadow[4];
    Fvector4 lmap[2];
    Fvector4 xform[3];
    Fvector4 air; // DaAirLamp
    Fvector4 pad[2];
};
static_assert(sizeof(DaLvLight) == 256, "r3\\da_light_volumes.h: DA_LV_STRIDE");
static_assert(offsetof(DaLvLight, xform) == 160, "r3\\da_light_volumes.h: DA_LV_XFORM_OFFSET");
static_assert(offsetof(DaLvLight, air) == 208, "r3\\da_light_volumes.h: DA_LV_AIR_OFFSET");

// The lighting: what accum_base.ps reads, added to the accumulator on the G-buffer's pixels (stencil bit 0) the volume
// covers. A volume the eye sees from outside draws its front faces with the depth test as the scene's, which the
// coarse depth culling keeps (element 1): what stands before it fails. One the near plane cuts draws its back faces with
// the test inverted (element 0): what lies behind it fails, the sky too. The rest is the shader's reach test.
constexpr u32 kInside = 0, kOutside = 1;

class CBlender_da_lv : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: light volumes"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override
    {
        IBlender::Compile(C);
        if (C.iElement > kOutside)
            return;
        const bool inside = C.iElement == kInside;
        C.r_Pass("da_light_volume", "da_light_volume", FALSE, TRUE, FALSE, TRUE, gvk::LEGACY_BLEND_ONE, gvk::LEGACY_BLEND_ONE);
        C.PassSET_ZB(TRUE, FALSE, inside);
        C.r_CullMode(inside ? gvk::LEGACY_CULL_CW : gvk::LEGACY_CULL_CCW);
        C.r_Stencil(TRUE, gvk::CMP_EQUAL, 0x01, 0x00, gvk::LEGACY_STENCILOP_KEEP, gvk::LEGACY_STENCILOP_KEEP, gvk::LEGACY_STENCILOP_KEEP);
        C.r_StencilRef(0x01);
        C.r_dx11Texture("s_position", r2_RT_P);
        C.r_dx11Texture("s_diffuse", r2_RT_albedo);
        C.r_dx11Texture("s_material", r2_material);
        C.r_dx11Texture("s_smap", r2_RT_smap_depth);
        C.r_dx11Sampler("smp_nofilter");
        C.r_dx11Sampler("smp_material");
        C.r_dx11Sampler("smp_rtlinear");
        C.r_dx11Sampler("smp_smap");
        C.r_End();
    }
};

struct State
{
    ref_shader shader;
    ref_texture default_projector;
    gvk::Buffer* buf{};
    gvk::ShaderResourceView* srv{};
    bool failed = false;
    bool warned_lights = false, warned_projectors = false;

    u32 frame = u32(-1);
    u32 used = 0; // the frame's records so far
    xr_vector<DaLvLight> records;
    CTexture* projectors[kProjectorSlots]{};
    u32 projector_count = 0;
} g;

void release_all()
{
    _RELEASE(g.srv);
    _RELEASE(g.buf);
    g.shader.destroy();
    g.default_projector.destroy();
    g.failed = false;
}

bool ensure_resources()
{
    if (g.failed)
        return false;
    if (g.shader)
        return true;
    static CBlender_da_lv blender;
    g.shader.create(&blender, "r2" DELIMITER "da_light_volume");
    // The stock spot's projector where a lamp names none (s_accum_spot).
    g.default_projector.create("lights" DELIMITER "lights_spot01");

    gvk::BufferDesc desc{};
    desc.ByteWidth = kMaxLights * sizeof(DaLvLight);
    desc.Usage = gvk::USAGE_DEFAULT;
    desc.BindFlags = gvk::BIND_SHADER_RESOURCE;
    desc.MiscFlags = gvk::RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
    gvk::ShaderResourceViewDesc view{};
    view.Format = gvk::FORMAT_R32_TYPELESS;
    view.ViewDimension = gvk::SRV_DIMENSION_BUFFEREX;
    view.BufferEx.Flags = gvk::BUFFEREX_SRV_FLAG_RAW;
    view.BufferEx.NumElements = desc.ByteWidth / 4;
    if (!g.shader || !g.shader->E[kInside] || !g.shader->E[kOutside] || gvk::Failed(HW.pDevice->CreateBuffer(&desc, nullptr, &g.buf)) ||
        gvk::Failed(HW.pDevice->CreateShaderResourceView(g.buf, &view, &g.srv)))
    {
        Msg("! [light volumes] the shader or the lamp buffer could not be made: the local lamps light nothing");
        release_all();
        g.failed = true;
        return false;
    }
    return true;
}

// Fmatrix's columns as the shader's rows (the stock m_lmap rows, the m_shadow constant).
void rows(const Fmatrix& M, Fvector4* out, u32 count)
{
    for (u32 i = 0; i < count; ++i)
        out[i].set(M[0][i], M[1][i], M[2][i], M[3][i]);
}

// accum_spot: the shadow map rect of the atlas and the projector's whole frame, both from view space.
void shadow_xforms(light* L, Fmatrix& shadow, Fmatrix& lmap)
{
    const float smapsize = float(RImplementation.o.smapsize);
    const float texel = .5f / smapsize;
    const float range = ps_r2_ls_depth_scale;
    const float bias = ps_r2_ls_depth_bias;
    const auto frame = [&](float dim, float sx, float sy, Fmatrix& out) {
        const Fmatrix adjust = {
            {dim / 2.f, 0.0f, 0.0f}, 0.0f,
            {0.0f, -dim / 2.f, 0.0f}, 0.0f,
            {0.0f, 0.0f, range}, 0.0f,
            {dim / 2.f + sx + texel, dim / 2.f + sy + texel, bias}, 1.0f
        };
        Fmatrix project;
        project.mul(adjust, L->X.S.project);
        out.mul(L->X.S.view, Device.mInvView);
        out.mulA_44(project);
    };
    frame(float(L->X.S.size - 2) / smapsize, float(L->X.S.posX + 1) / smapsize, float(L->X.S.posY + 1) / smapsize, shadow);
    frame(1.f, 0.f, 0.f, lmap);
}

u32 projector_slot(light* L)
{
    CTexture* texture = L->projector ? L->projector._get() : g.default_projector._get();
    if (!texture)
        return 0;
    for (u32 i = 0; i < g.projector_count; ++i)
    {
        if (g.projectors[i] == texture)
            return i;
    }
    if (g.projector_count == kProjectorSlots)
    {
        if (!g.warned_projectors)
        {
            g.warned_projectors = true;
            Msg("! [light volumes] more than %u projector textures in one batch: the rest take the first", kProjectorSlots);
        }
        return 0;
    }
    g.projectors[g.projector_count] = texture;
    return g.projector_count++;
}

// The near plane cuts the volume, or soon may: the radius of the sphere about the lamp that holds its mesh (du_cone
// reaches 1 / cos of the half cone along its slant, du_sphere and the cube face's cap the range), with a margin.
bool near_cut(const Fvector& place, const float reach)
{
    Fvector p;
    Device.mView.transform_tiny(p, place);
    return p.z - reach <= VIEWPORT_NEAR * 4.f;
}

bool near_cut(light* L, u32 type)
{
    return near_cut(L->position, type == kSpot ? L->range / std::max(_cos(L->cone * .5f), .1f) : L->range * (type == kFace ? 1.05f : 1.f));
}

DaLvLight make_record(const EffectLight& light)
{
    DaLvLight r{};
    Fvector p;
    Device.mView.transform_tiny(p, light.place);
    const float reach = light.range * .95f;
    r.pos.set(p.x, p.y, p.z, 1.f / (reach * reach));
    r.color.set(light.color.x, light.color.y, light.color.z, u_diffuse2s(light.color.x, light.color.y, light.color.z));
    r.dir.x = light.falloff - 1.f;
    r.info[0] = kPoint;
    r.info[1] = kEnabled | (light.falloff != 1.f ? kFalloff : 0);
    for (u32 i = 0; i < 3; ++i)
    {
        r.xform[i][i] = light.range;
        r.xform[i].w = light.place[i];
    }
    const DaAirLamp air = da_air_glow(light.range, light.volumetric);
    r.air.set(air.gain, air.inv_reach2, 0.f, 0.f);
    return r;
}

DaLvLight make_record(light* L, u32 type, u32 flags, bool lod)
{
    // A torch's beam is computed from the angle (r3\da_torch_beam.h): it takes no projector.
    const TorchBeam beam = L->torch_beam();
    if (beam != TorchBeam::none)
        flags = (flags & ~(kLmapXform | kLmapShadow)) | kBeam | (beam == TorchBeam::wide ? kBeamWide : 0);

    DaLvLight r{};
    Fvector p;
    Device.mView.transform_tiny(p, L->position);
    const float R = L->range * .95f;
    r.pos.set(p.x, p.y, p.z, 1.f / (R * R));

    Fvector c{ L->color.r, L->color.g, L->color.b };
    if (lod)
        c.mul(L->get_LOD());
    // The stock cookies held the highlight's share in alpha, 0.85 of the light's.
    r.color.set(c.x, c.y, c.z, u_diffuse2s(c) * (beam != TorchBeam::none ? .85f : 1.f));

    Fvector d;
    Device.mView.transform_dir(d, L->direction);
    d.normalize_safe();
    r.dir.set(d.x, d.y, d.z, _cos(L->cone * .5f));

    u32 face = 0;
    if (type == kFace && L->omnipart_owner)
    {
        for (u32 f = 0; f < 6; ++f)
        {
            if (L->omnipart_owner->omnipart[f] == L)
                face = f;
        }
    }
    r.info[0] = type | (face << 4);
    r.info[1] = flags | kEnabled;
    r.info[2] = (flags & kShadowRt) ? u32(std::max(da_rt_lamp_slot(L), 0)) : 0;
    r.info[3] = (flags & (kLmapXform | kLmapShadow)) ? projector_slot(L) : 0;

    if (type != kPoint)
    {
        Fmatrix shadow, lmap;
        shadow_xforms(L, shadow, lmap);
        // An unshadowed spot projects through its own frame: the stock shader then read m_shadow = m_lmap.
        rows((flags & kShadow) ? shadow : lmap, r.shadow, 4);
        rows(lmap, r.lmap, 2);
    }

    L->xform_calc();
    Fmatrix xform = L->m_xform;
    // A cube face's mesh reaches 5 % past its edges, the pixel's own face test (da_light_volume.ps) keeping one face
    // to a pixel. Fitted exactly, the face beside a surface pixel at the edge ended its volume on that pixel's own
    // depth, the depth test dropped it, and a strip along every edge was lit by no face: under a lamp held at the hip,
    // the dark outline of a square on the ground.
    if (type == kFace)
    {
        xform.i.mul(1.05f);
        xform.j.mul(1.05f);
    }
    rows(xform, r.xform, 3);

    const DaAirLamp air = da_air_lamp(*L, (flags & kShadow) != 0);
    r.air.set(air.gain, air.inv_reach2, 0.f, 0.f);
    return r;
}

// The records' part in the air: the bounds of the spheres their light in it stays in, a cone's the smallest about it.
DaLvAir air_extent(const xr_vector<DaLvLight>& records, u32 first)
{
    DaLvAir out;
    out.first = first;
    constexpr float kWide = 1e4f;
    out.z0 = out.x0 = out.y0 = kWide;
    out.z1 = 0.f;
    out.x1 = out.y1 = -kWide;
    for (const DaLvLight& r : records)
    {
        if (r.air.x <= 0.f)
            continue;
        const float reach = 1.f / _sqrt(r.air.y);
        float along = 0.f, radius = reach;
        if ((r.info[0] & 15) == kSpot)
        {
            const float cosine = std::max(r.dir.w, 0.f);
            along = cosine > 0.7071f ? reach * .5f / cosine : reach * cosine;
            radius = cosine > 0.7071f ? along : reach * _sqrt(1.f - cosine * cosine);
        }
        const Fvector c{ r.pos.x + r.dir.x * along, r.pos.y + r.dir.y * along, r.pos.z + r.dir.z * along };
        const float z0 = c.z - radius, z1 = c.z + radius;
        if (z1 <= VIEWPORT_NEAR)
            continue;
        out.count = u32(records.size());
        out.z0 = std::min(out.z0, std::max(z0, 0.f));
        out.z1 = std::max(out.z1, z1);
        if (z0 <= VIEWPORT_NEAR)
        {
            out.x0 = out.y0 = -kWide;
            out.x1 = out.y1 = kWide;
            continue;
        }
        // A side away from the axis is seen widest at the near depth, one across the axis at the far one.
        const auto low = [&](float v) { return v / (v < 0.f ? z0 : z1); };
        const auto high = [&](float v) { return v / (v > 0.f ? z0 : z1); };
        out.x0 = std::min(out.x0, low(c.x - radius));
        out.x1 = std::max(out.x1, high(c.x + radius));
        out.y0 = std::min(out.y0, low(c.y - radius));
        out.y1 = std::max(out.y1, high(c.y + radius));
    }
    return out;
}

// The projectors of the last draw, a texture nobody bound yet loaded on first use, as the stock pass did through its
// shader.
void projector_views(gvk::ShaderResourceView** views)
{
    for (u32 i = 0; i < g.projector_count; ++i)
    {
        CTexture* texture = g.projectors[i];
        if (gvk::Resource* surface = texture->surface_get())
            surface->Release();
        views[i] = texture->get_SRView();
    }
}
} // namespace

void da_lv_set_axes(CBackend& cmd_list)
{
    // The world's axes in view space, for the cube faces of the point lamps; the first carries the share of one traced
    // ray of a lamp's visibility.
    for (u32 a = 0; a < 3; ++a)
    {
        const Fvector axis{ a == 0 ? 1.f : 0.f, a == 1 ? 1.f : 0.f, a == 2 ? 1.f : 0.f };
        Fvector v;
        Device.mView.transform_dir(v, axis);
        cmd_list.set_ca("da_lv_axes", a, v.x, v.y, v.z, a ? 0.f : 1.f / float(da_rt_lamp_rays()));
    }
}

void da_lv_bind_compute(CBackend& cmd_list)
{
    gvk::ShaderResourceView* views[2 + kProjectorSlots]{ g.srv, nullptr };
    projector_views(views + 2);
    cmd_list.set_Resources(gvk::Stage::CS, kFirstSlot, 2 + kProjectorSlots, views);
}

DaLvAir da_lv_draw(CBackend& cmd_list, const xr_vector<light*>& shadowed, const xr_vector<light*>* unshadowed)
{
    const std::span<const EffectLight> of_effects = unshadowed ? RImplementation.Effects.Lights() : std::span<const EffectLight>{};
    if (shadowed.empty() && (!unshadowed || unshadowed->empty()) && of_effects.empty())
        return {};
    if (!ensure_resources())
        return {};
    if (g.frame != Device.dwFrame)
    {
        g.frame = Device.dwFrame;
        g.used = 0;
    }

    // The records grouped by volume - the spheres, the cones, the cube faces - and by side of the near plane.
    static xr_vector<DaLvLight> groups[kTypes][2];
    for (auto& type : groups)
    {
        for (auto& side : type)
            side.clear();
    }
    g.projector_count = 0;
    const auto add = [](light* L, u32 type, u32 flags, bool lod) {
        groups[type][near_cut(L, type) ? kInside : kOutside].push_back(make_record(L, type, flags, lod));
    };
    const u32 smapsize = u32(RImplementation.o.smapsize);
    for (light* L : shadowed)
    {
        const bool face = L->flags.type == IRender_Light::OMNIPART;
        // The whole atlas is the projector's frame too (the stock "fullsize" shader); a point lamp's faces project
        // nothing.
        // A ray traced lamp has no rect in the atlas: its projector goes through its own frame, as an unshadowed spot's.
        if (da_rt_lamp_slot(L) >= 0)
        {
            add(L, face ? kFace : kSpot, kShadowRt | (face ? 0 : kLmapShadow), true);
            continue;
        }
        const u32 lmap = face ? 0 : (L->X.S.size == smapsize ? kLmapShadow : kLmapXform);
        add(L, face ? kFace : kSpot, kShadow | lmap, true);
    }
    if (unshadowed)
    {
        for (light* L : *unshadowed)
        {
            // A lamp the stock lit without a shadow takes the rays' when they shade it (raytracing.md 3.15).
            const u32 traced = da_rt_lamp_slot(L) >= 0 ? kShadowRt : 0u;
            if (L->flags.type == IRender_Light::POINT)
                add(L, kPoint, traced, false);
            else
            {
                const bool face = L->flags.type == IRender_Light::OMNIPART;
                add(L, face ? kFace : kSpot, traced | (face ? 0 : kLmapShadow), true);
            }
        }
    }

    // They take the room the lamps leave.
    size_t room = kMaxLights - std::min<size_t>(kMaxLights, g.used + shadowed.size() + (unshadowed ? unshadowed->size() : 0));
    for (const EffectLight& light : of_effects)
    {
        Fvector place = light.place;
        if (!room || !RImplementation.ViewBase.testSphere_dirty(place, light.range))
            continue;
        --room;
        groups[kPoint][near_cut(light.place, light.range) ? kInside : kOutside].push_back(make_record(light));
    }

    g.records.clear();
    u32 first[kTypes][2], count[kTypes][2];
    for (u32 t = 0; t < kTypes; ++t)
    {
        for (u32 side = 0; side < 2; ++side)
        {
            first[t][side] = g.used + u32(g.records.size());
            count[t][side] = u32(groups[t][side].size());
            g.records.insert(g.records.end(), groups[t][side].begin(), groups[t][side].end());
        }
    }
    if (g.used + g.records.size() > kMaxLights)
    {
        if (!g.warned_lights)
        {
            g.warned_lights = true;
            Msg("! [light volumes] more than %u local lamps in one frame: the rest light nothing", kMaxLights);
        }
        return {};
    }
    RImplementation.Stats.l_visible += u32(g.records.size());

    // Into the frame's own region of the buffer, before anything of the draws is bound.
    gvk::Context* ctx = HW.get_context(cmd_list.context_id);
    {
        const gvk::Box box{ u32(g.used * sizeof(DaLvLight)), 0, 0,
            u32((g.used + g.records.size()) * sizeof(DaLvLight)), 1, 1 };
        ctx->UpdateSubresource(g.buf, 0, &box, g.records.data(), 0, 0);
    }
    // Rays do the lamps in the air at once (da_rt_air_lamps_pass).
    const DaLvAir air = da_rt_air_lamps_live() ? DaLvAir{} : air_extent(g.records, g.used);
    g.used += u32(g.records.size());

    const auto bind = [&](u32 side) {
        cmd_list.set_Element(g.shader->E[side]);
        cmd_list.set_xform_world(Fidentity);
        cmd_list.set_xform_view(Device.mView);
        cmd_list.set_xform_project(da_jitter_project(Device.mProject));
        da_lv_set_axes(cmd_list);
    };
    // The volume passes before leave their lamp's rect.
    cmd_list.set_Scissor(nullptr);

    gvk::ShaderResourceView* views[2 + kProjectorSlots + kRtMasks]{ g.srv, nullptr };
    views[2 + kProjectorSlots] = da_rt_lamp_view();
    projector_views(views + 2);
    cmd_list.set_Resources(gvk::Stage::PS, kFirstSlot, 2 + kProjectorSlots + kRtMasks, views);
    cmd_list.set_Resource(gvk::Stage::VS, kFirstSlot, g.srv);

    {
        const CRenderTarget& T = *frame_target();
        SGeometry* geoms[kTypes] = { T.volume_point()._get(), T.volume_spot()._get(), T.volume_omnipart()._get() };
        constexpr u32 vertices[kTypes] = { DU_SPHERE_NUMVERTEX, DU_CONE_NUMVERTEX, DU_SPHERE_PART_NUMVERTEX };
        constexpr u32 faces[kTypes] = { DU_SPHERE_NUMFACES, DU_CONE_NUMFACES, DU_SPHERE_PART_NUMFACES };

        da_vrs_scope vrs(cmd_list, VrsPass::Lights);
        GpuTimers.Begin(CGpuTimers::LightVolumes);
        for (u32 side : { kOutside, kInside })
        {
            bool bound = false;
            for (u32 t = 0; t < kTypes; ++t)
            {
                if (!count[t][side])
                    continue;
                if (!bound)
                {
                    bind(side);
                    bound = true;
                }
                cmd_list.set_c("da_lv", float(first[t][side]), 0.f, 0.f, 0.f);
                cmd_list.set_Geometry(geoms[t]);
                cmd_list.RenderInstanced(gvk::PT_TRIANGLELIST, 0, 0, vertices[t], 0, faces[t], count[t][side]);
            }
        }
        GpuTimers.End(CGpuTimers::LightVolumes);
    }

    // The sheets that return the light of these lamps to the viewer.
    if (!RImplementation.get_imm_context().retro.sheets.empty())
    {
        static xr_vector<retro::Lamp> lamps;
        lamps.clear();
        for (u32 i = 0; i < u32(g.records.size()); ++i)
        {
            const DaLvLight& r = g.records[i];
            const u32 type = r.info[0] & 15;
            // The pyramid of a cube face lies in the cone through its corners.
            const float cos_half = type == kSpot ? r.dir.w : type == kFace ? .577f : -2.f;
            lamps.push_back({{r.pos.x, r.pos.y, r.pos.z}, r.pos.w, {r.dir.x, r.dir.y, r.dir.z}, cos_half, first[0][0] + i});
        }
        da_retro_draw_sheets(cmd_list, lamps);
    }
    return air;
}

void da_lv_reset()
{
    release_all();
    g.records.clear();
    g.projector_count = 0;
    g.frame = u32(-1);
    g.used = 0;
}
} // namespace xray::render
