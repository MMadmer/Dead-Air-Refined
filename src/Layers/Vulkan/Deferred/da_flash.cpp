// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The light of a lightning discharge (env/Lightning.h) on the world, beside the sun's: a channel lights from its own side
// with the shadows it casts, and every discharge lights the clouds, whose half of the sky lights what sees it.

#include "stdafx.h"

#include "Layers/Vulkan/Render/da_clusters.h"
#include "Layers/Vulkan/Render/da_veg.h"
#include "Layers/Vulkan/Render/da_voxel.h"
#include "xrCore/Tuning.h"
#include "xrEngine/env/EnvironmentFrame.h"

namespace xray::render
{
namespace
{
struct FlashLight
{
    // Of a channel's light what comes straight from it and what comes back from the clouds; a discharge that stays in the
    // cloud has the clouds alone.
    float channel{}, channel_sky{}, cloud_sky{};
    u32 map_size{}, map_kept{};

    void Read(const Tuning::Section& in)
    {
        in(channel, "channel");
        in(channel_sky, "channel_sky");
        in(cloud_sky, "cloud_sky");
        in(map_size, "map_size", 16u, 8192u);
        in(map_kept, "map_kept");
    }
};
const Tuning::Table<FlashLight> g_flash_light{"engine_lightning_flash"};

// (A discharge is a light of the sky as the sun is, and is off with it.)
bool sky_lights_the_world() { return ps_r2_ls_flags.test(R2FLAG_SUN) && !RImplementation.o.sunstatic; }
} // namespace

const Fmatrix* render_flash::map() const
{
    const env::LightningFrame& flash = env::frame().lightning;
    return flash.active && drawn == flash.number ? &combine : nullptr;
}

void render_flash::hold_map(bool wanted)
{
    ref_rt& target = frame_target()->rt_smap_flash;
    if (wanted)
    {
        wanted_at = Device.dwTimeContinual;
        if (target)
            return;
        const u32 side = g_flash_light->map_size;
        target.create(r2_RT_smap_flash, side, side, RImplementation.o.smap_format);
    }
    else
    {
        if (!target || Device.dwTimeContinual - wanted_at < g_flash_light->map_kept)
            return;
        target.destroy();
    }
    drawn = 0;
}

void render_flash::init()
{
    o.active = false;
    const env::LightningFrame& flash = env::frame().lightning;
    hold_map((flash.storm || flash.active) && sky_lights_the_world());
    if (!flash.active || !sky_lights_the_world() || flash.hidden || drawn == flash.number)
        return;
    // (None is free: the next frame draws it.)
    context_id = RImplementation.alloc_context();
    if (context_id == R_dsgraph_structure::INVALID_CONTEXT_ID)
        return;

    o.active = true;
    o.mt_calc_enabled = RImplementation.o.mt_calculate;
    o.mt_draw_enabled = RImplementation.o.mt_render;
    drawn = flash.number;

    middle = Device.vCameraPosition;
    direction.invert(flash.direction);
    Fvector right, up;
    Fvector::generate_orthonormal_basis_normalized(direction, up, right);
    Fmatrix view, project;
    const SkyMapFlash& square = *g_sky_map_flash;
    view.build_camera_dir(Fvector().mad(middle, direction, -square.before), direction, up);
    project.build_projection_ortho(2.f * square.half, 2.f * square.half, 0.f, square.before + square.behind);
    combine.mul(project, view);
}

void render_flash::calculate()
{
    auto& dsgraph = RImplementation.get_context(context_id);
    dsgraph.o.phase = CRender::PHASE_SMAP;
    dsgraph.r_pmask(true, false);
    dsgraph.o.sector_id = RImplementation.get_largest_sector();
    dsgraph.o.xform = combine;
    dsgraph.o.view_frustum.CreateFromMatrix(combine, FRUSTUM_P_ALL & (~FRUSTUM_P_NEAR));
    dsgraph.o.view_pos.mad(middle, direction, -g_sky_map_flash->before);
    dsgraph.o.mt_calculate = o.mt_calc_enabled;
    dsgraph.build_subspace();
}

void render_flash::render()
{
    if (!o.active)
        return;

    auto& dsgraph = RImplementation.get_context(context_id);
    auto& cmd = dsgraph.cmd_list;
    CRenderTarget& T = *frame_target();
    GPU_MARK_CTX(cmd, FLASH);
    da_clusters_cull(dsgraph, da_clusters_shadow_view(Fidentity, combine, float(T.rt_smap_flash->dwWidth), 2));
    T.phase_smap_ortho(cmd, T.rt_smap_flash, combine);
    cmd.ClearZB(T.rt_smap_flash, 1.0f);
    cmd.StateManager.OverrideDepthBias(true, ps_r__smap_depth_bias, ps_r__smap_slope_bias);
    dsgraph.render_graph(0);
    cmd.StateManager.OverrideDepthBias(false);
}

void render_flash::flush()
{
    if (!o.active)
        return;

    RImplementation.get_context(context_id).cmd_list.submit();
    RImplementation.release_context(context_id);

    // (Submitting clears the immediate context: its backend's cache of states starts anew.)
    RCache.Invalidate();
    // The plants and the voxel terrain cast as they do into a lamp's map, one that shines from the middle of the square.
    const ref_rt& target = frame_target()->rt_smap_flash;
    const float half = g_sky_map_flash->half, reach = 1.5f * half;
    const DaVegLight caster{this, middle, direction, reach, 2.f * std::atan(half / reach), target->dwWidth, combine};
    da_veg_lights_prepare(RCache, &caster, 1);
    da_voxel_lights_prepare(RCache, &caster, 1);
    if (da_veg_light_casts(this) || da_voxel_light_casts(this))
    {
        frame_target()->phase_smap_ortho(RCache, target, combine);
        RCache.StateManager.OverrideDepthBias(true, ps_r__smap_depth_bias, ps_r__smap_slope_bias);
        if (da_veg_light_casts(this))
            da_veg_render_light(RCache, this);
        if (da_voxel_light_casts(this))
            da_voxel_render_light(RCache, this);
        RCache.StateManager.OverrideDepthBias(false);
    }

    RCache.set_xform_world(Fidentity);
    RCache.set_xform_view(Device.mView);
    RCache.set_xform_project(da_jitter_project(Device.mProject));
}

void CRenderTarget::phase_flash(CBackend& cmd_list)
{
    const env::LightningFrame& flash = env::frame().lightning;
    if (!flash.active || !sky_lights_the_world())
        return;
    GPU_MARK_CTX(cmd_list, phase_flash);

    Fvector dir, color;
    Device.mView.transform_dir(dir, Fvector().invert(flash.direction));
    dir.normalize();
    color.mul(flash.sun, ps_r2_sun_lumscale);

    // From the eye's space to the map's texture.
    const Fmatrix* const map = RImplementation.r_flash.map();
    Fmatrix shadow = Fidentity;
    if (map)
    {
        const Fmatrix to_texture{
            {0.5f, 0.0f, 0.0f}, 0.0f,
            {0.0f, -0.5f, 0.0f}, 0.0f,
            {0.0f, 0.0f, 1.0f}, 0.0f,
            {0.5f, 0.5f, 0.0f}, 1.0f
        };
        shadow.mul(Fmatrix().mul(to_texture, *map), Device.mInvView);
    }

    phase_accumulator(cmd_list);

    // da_fullscreen's quad: xy the clip-space corner, zw the texture coordinate.
    u32 offset;
    FVF::TL* pv = static_cast<FVF::TL*>(RImplementation.Vertex.Lock(4, g_combine->vb_stride, offset));
    pv++->set(-1.f, 1.f, 0.f, 1.f, 0u, 0.f, 0.f);
    pv++->set(-1.f, -1.f, 0.f, 0.f, 0u, 0.f, 0.f);
    pv++->set(1.f, 1.f, 1.f, 1.f, 0u, 0.f, 0.f);
    pv->set(1.f, -1.f, 1.f, 0.f, 0u, 0.f, 0.f);
    RImplementation.Vertex.Unlock(4, g_combine->vb_stride);

    cmd_list.set_Geometry(g_combine);
    cmd_list.set_Element(s_flash->E[0]);
    cmd_list.set_c("Ldynamic_dir", dir.x, dir.y, dir.z, 0.f);
    cmd_list.set_c("Ldynamic_color", color.x, color.y, color.z, u_diffuse2s(color));
    cmd_list.set_c("m_flash_shadow", shadow);
    cmd_list.set_c("da_flash_light", flash.hidden ? 0.f : g_flash_light->channel,
        flash.hidden ? g_flash_light->cloud_sky : g_flash_light->channel_sky,
        map ? 1.f / float(rt_smap_flash->dwWidth) : 0.f, 0.f);
    cmd_list.set_CullMode(CULL_NONE);
    cmd_list.set_Stencil(TRUE, gvk::CMP_LESSEQUAL, 0x01, 0xff, 0x00);
    cmd_list.set_ColorWriteEnable();
    cmd_list.Render(gvk::PT_TRIANGLELIST, offset, 0, 4, 0, 2);
}
} // namespace xray::render
