// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "da_retro_draw.h"

#include "da_light_grid.h"
#include "da_light_grid_math.h"
#include "da_lamp_light.h"
#include "da_light_volumes.h"
#include "Layers/Vulkan/Backend/BufferUtils.h"
#include "Layers/Vulkan/Backend/GpuTimers.h"
#include "Layers/Vulkan/Render/FBasicVisual.h"
#include "Layers/Vulkan/Render/RetroConfig.h"
#include "Layers/Vulkan/Render/da_retro.h"
#include "Layers/Vulkan/Render/da_temporal.h"
#include "xrCDB/xrCDB.h"
#include "xrCDB/xr_area.h"
#include "xrEngine/IGame_Level.h"
#include "xrMaterialSystem/GameMtlLib.h"

#include <cstring>

namespace xray::render
{
namespace
{
constexpr u32 kEyes = 256; // of a frame
constexpr u32 kRecordSlot = 16; // t16 of da_retro_eyes.vs

// Over the surface itself: da_retro_sheet.ps keeps the pixels the G-buffer has of it.
class CBlender_da_retro_sheet final : public IBlender
{
    const RetroMesh m_mesh;

public:
    explicit CBlender_da_retro_sheet(RetroMesh mesh) : m_mesh(mesh) {}
    LPCSTR getComment() override { return "INTERNAL: sheets that return light"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override
    {
        IBlender::Compile(C);
        if (C.iElement != 0)
            return;
        if (m_mesh == RetroMesh::level)
            C.r_Pass("da_retro_sheet", "da_retro_sheet", FALSE, TRUE, FALSE, TRUE, gvk::LEGACY_BLEND_ONE, gvk::LEGACY_BLEND_ONE);
        else
            C.r_Pass("da_retro_sheet_model", "da_retro_sheet", FALSE, TRUE, FALSE, TRUE, gvk::LEGACY_BLEND_ONE, gvk::LEGACY_BLEND_ONE);
        C.PassSET_ZB(TRUE, FALSE);
        C.r_CullMode(gvk::LEGACY_CULL_CCW);
        C.r_Texture("s_position", r2_RT_P);
        C.r_Texture("s_smap", r2_RT_smap_depth);
        C.r_SamplerState("smp_nofilter");
        C.r_SamplerState("smp_rtlinear");
        C.r_SamplerState("smp_smap");
        C.r_End();
    }
};

class CBlender_da_retro_eyes final : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: eyes that return light"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override
    {
        IBlender::Compile(C);
        if (C.iElement != 0)
            return;
        C.r_Pass("da_retro_eyes", "da_retro_eyes", FALSE, TRUE, FALSE, TRUE, gvk::LEGACY_BLEND_ONE, gvk::LEGACY_BLEND_ONE);
        C.PassSET_ZB(TRUE, FALSE);
        C.r_CullMode(gvk::LEGACY_CULL_NONE);
        // The alpha of the scene is the share of the sky.
        C.r_ColorWriteEnable(true, true, true, false);
        C.r_Texture("s_tonemap", r2_RT_luminance_cur);
        C.r_Texture("s_da_lights", "$user$da_lights");
        C.r_End();
    }
};

struct Retro
{
    ref_shader sheets[size_t(RetroMesh::count)];
    ref_shader eyes;
    VertexStagingBuffer vb;
    IndexStagingBuffer ib;
    ref_geom quad;
    gvk::Buffer* buffer{};
    gvk::ShaderResourceView* view{};
    bool failed{};
    retro::EyeRecord records[kEyes];
} g_retro;

ShaderElement* sheet_shader(RetroMesh mesh)
{
    ref_shader& shader = g_retro.sheets[size_t(mesh)];
    if (!shader)
    {
        CBlender_da_retro_sheet blender(mesh);
        RImplementation.shader_option_skinning(mesh == RetroMesh::skin);
        shader.create(&blender, "r2" DELIMITER "da_retro_sheet");
        RImplementation.shader_option_skinning(false);
    }
    return shader ? shader->E[0]._get() : nullptr;
}

bool eyes_ready()
{
    if (g_retro.failed || g_retro.view)
        return !g_retro.failed;
    CBlender_da_retro_eyes blender;
    g_retro.eyes.create(&blender, "r2" DELIMITER "da_retro_eyes");

    const Fvector corners[4]{{-1.f, -1.f, 0.f}, {-1.f, 1.f, 0.f}, {1.f, 1.f, 0.f}, {1.f, -1.f, 0.f}};
    constexpr u16 faces[]{0, 1, 2, 0, 2, 3};
    g_retro.vb.CreateInPool(RImplementation.ModelGeometry, corners, u32(std::size(corners)), sizeof(corners[0]));
    g_retro.ib.CreateInPool(RImplementation.ModelGeometry, faces, u32(std::size(faces)));
    g_retro.quad.create(gvk::FVF_XYZ, g_retro.vb, g_retro.ib);

    gvk::BufferDesc desc{};
    desc.ByteWidth = sizeof(g_retro.records);
    desc.Usage = gvk::USAGE_DEFAULT;
    desc.BindFlags = gvk::BIND_SHADER_RESOURCE;
    desc.MiscFlags = gvk::RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
    gvk::ShaderResourceViewDesc view{};
    view.Format = gvk::FORMAT_R32_TYPELESS;
    view.ViewDimension = gvk::SRV_DIMENSION_BUFFEREX;
    view.BufferEx.Flags = gvk::BUFFEREX_SRV_FLAG_RAW;
    view.BufferEx.NumElements = desc.ByteWidth / 4;
    if (!g_retro.eyes || !g_retro.eyes->E[0] || gvk::Failed(HW.pDevice->CreateBuffer(&desc, nullptr, &g_retro.buffer)) ||
        gvk::Failed(HW.pDevice->CreateShaderResourceView(g_retro.buffer, &view, &g_retro.view)))
    {
        Msg("! [retroreflection] the shader or the buffer of the eyes could not be made: none is drawn");
        g_retro.failed = true;
    }
    return !g_retro.failed;
}

retro::Lamp lamp_of(const light_grid::Light& lamp, u32 index)
{
    return {{lamp.pos.x, lamp.pos.y, lamp.pos.z}, lamp.pos.w, {lamp.dir.x, lamp.dir.y, lamp.dir.z}, lamp.dir.w, index};
}

// The share of the lamp's light the level lets through to the eye.
float through_level(const Fvector& eye, const light_grid::Light& lamp)
{
    float fixture; // the reach of what the lamp is held by: none of it is in the way
    std::memcpy(&fixture, &lamp.info[3], sizeof(fixture));
    Fvector way;
    way.sub(Fvector{lamp.pos.x, lamp.pos.y, lamp.pos.z}, eye);
    const float range = way.magnitude() - std::max(fixture, g_lamp_light->least_fixture);
    if (range <= EPS_L)
        return 1.f;
    way.normalize();
    float share = 1.f;
    CDB::ray_visit(
        0, *g_pWorld->ObjectSpace.GetStaticModel(), eye, way, range,
        [](void* context, const CDB::RAY_HIT& hit) {
            float& left = *static_cast<float*>(context);
            left *= GMLib.GetMaterialByIdx(u16(hit.material))->fVisTransparencyFactor;
            return left > 1.f / 255.f;
        },
        &share);
    return share;
}
} // namespace

void da_retro_draw_sheets(CBackend& cmd_list, std::span<const retro::Lamp> lamps)
{
    bool begun = false;
    for (const RetroView::Sheet& sheet : RImplementation.get_imm_context().retro.sheets)
    {
        const retro::Config::Sheet& look = da_retro_config().sheet(sheet.number);
        Fvector centre;
        Device.mView.transform_tiny(centre, sheet.bounds.P);
        Fvector4 chosen{};
        u32 count = 0;
        for (const retro::Lamp& lamp : lamps)
        {
            if (!retro::may_return(centre, sheet.bounds.R, Fvector{0.f, 0.f, 0.f}, lamp, look.reach))
                continue;
            chosen[count++] = float(lamp.index);
            if (count == retro::kLamps)
                break;
        }
        if (!count)
            continue;
        ShaderElement* const element = sheet_shader(sheet.mesh);
        if (!element)
            continue;
        if (!begun)
        {
            begun = true;
            GpuTimers.Begin(CGpuTimers::RetroSheets);
            cmd_list.set_xform_view(Device.mView);
            cmd_list.set_xform_project(da_jitter_project(Device.mProject));
        }
        cmd_list.set_Element(element);
        cmd_list.set_xform_world(sheet.xform);
        da_lv_set_axes(cmd_list);
        cmd_list.set_c("da_retro_look", look.light.x, look.light.y, look.light.z, look.width);
        cmd_list.set_c("da_retro_lamps", chosen);
        cmd_list.set_c("da_retro_count", float(count), float(look.part_count), 0.f, 0.f);
        for (u32 i = 0; i < look.part_count; ++i)
            cmd_list.set_ca("da_retro_parts", i, look.parts[i].x, look.parts[i].y, look.parts[i].z, look.parts[i].w);
        sheet.visual->Render(cmd_list, calcLOD(sheet.ssa), false);
    }
    if (begun)
        GpuTimers.End(CGpuTimers::RetroSheets);
}

u32 da_retro_light_eyes(CBackend& cmd_list)
{
    const xr_vector<retro::Eye>& eyes = RImplementation.get_imm_context().retro.eyes;
    const std::span<const light_grid::Light> lamps = da_light_grid_records();
    if (eyes.empty() || lamps.empty())
        return 0;

    const Fvector& viewer = Device.vCameraPosition;
    const float pixel = 2.f / (Device.mProject.j.y * float(Device.dwRenderHeight));
    u32 count = 0;
    for (const retro::Eye& eye : eyes)
    {
        if (count == kEyes)
            break;
        retro::EyeRecord& record = g_retro.records[count];
        if (!RImplementation.ViewBase.testSphere_dirty(eye.place, eye.radius) || !retro::make_disc(eye, viewer, pixel, record))
            continue;
        Fvector to_viewer;
        to_viewer.sub(viewer, eye.place).normalize();
        u32 shown = 0;
        for (u32 i = 0; i < u32(lamps.size()) && shown < retro::kLamps; ++i)
        {
            if (retro::returned(eye.place, to_viewer, lamp_of(lamps[i], i), eye.width) <= 0.f)
                continue;
            // The player's own shines from where he looks: the depth test is its shadow.
            const float share = lamps[i].info[0] & light_grid::kCarried ? 1.f : through_level(eye.place, lamps[i]);
            if (share > 1.f / 255.f)
                record.lamps[shown++] = retro::pack_lamp(i, share);
        }
        if (shown)
            ++count;
    }
    if (!count || !eyes_ready())
        return 0;
    const gvk::Box box{0, 0, 0, u32(count * sizeof(retro::EyeRecord)), 1, 1};
    HW.get_context(cmd_list.context_id)->UpdateSubresource(g_retro.buffer, 0, &box, g_retro.records, 0, 0);
    return count;
}

void da_retro_draw_eyes(CBackend& cmd_list, u32 count)
{
    cmd_list.set_Element(g_retro.eyes->E[0]);
    cmd_list.set_Geometry(g_retro.quad);
    cmd_list.set_Resource(gvk::Stage::VS, kRecordSlot, g_retro.view);
    cmd_list.set_xform_world(Fidentity);
    cmd_list.set_xform_view(Device.mView);
    cmd_list.set_xform_project(da_jitter_project(Device.mProject));
    cmd_list.RenderInstanced(gvk::PT_TRIANGLELIST, g_retro.vb.First(), 0, 4, g_retro.ib.First(), 2, count);
}

void da_retro_level_load()
{
    for (size_t mesh = 0; mesh < size_t(RetroMesh::count); ++mesh)
        sheet_shader(RetroMesh(mesh));
    eyes_ready();
}

void da_retro_reset()
{
    for (ref_shader& shader : g_retro.sheets)
        shader.destroy();
    g_retro.eyes.destroy();
    if (g_retro.quad)
    {
        g_retro.quad.destroy();
        g_retro.vb.Release();
        g_retro.ib.Release();
    }
    _RELEASE(g_retro.view);
    _RELEASE(g_retro.buffer);
    g_retro.failed = false;
}
} // namespace xray::render
