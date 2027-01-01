#include "stdafx.h"

#include "xrCore/Threading/TaskManager.hpp"

#include "xrEngine/Environment.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/CustomHUD.h"
#include "xrEngine/xr_object.h"

#include "Layers/Vulkan/Render/FBasicVisual.h"
#include "Layers/Vulkan/Render/da_decals.h"
#include "Layers/Vulkan/Render/da_ground.h"
#include "Layers/Vulkan/Render/da_snow.h"
#include "Layers/Vulkan/Render/da_prints.h"
#include "Layers/Vulkan/Render/da_grass_blades.h"
#include "Layers/Vulkan/Render/da_veg.h"
#include "Layers/Vulkan/Render/da_voxel.h"
#include "Layers/Vulkan/Render/da_rain_sheet.h"
#include "Layers/Vulkan/Render/da_far_lights.h"
#include "Layers/Vulkan/Render/da_ground_wet.h"
#include "Layers/Vulkan/Render/da_haze.h"
#include "Layers/Vulkan/Render/da_sky.h"
#include "Layers/Vulkan/Render/da_wind_local.h"
#include "Layers/Vulkan/Render/da_trees_bake.h"
#include "Layers/Vulkan/Render/da_clusters.h"
#include "Layers/Vulkan/Render/Skinning.h"
#include "Layers/Vulkan/Render/da_impostors.h"
#include "Layers/Vulkan/Render/da_ui_picture.h"
#include "Layers/Vulkan/Render/UIRender.h"
#include "Layers/Vulkan/Render/da_hzb.h"
#include "Layers/Vulkan/Deferred/da_framegen.h"
#include "Layers/Vulkan/Deferred/da_vrs.h"
#include "Layers/Vulkan/Deferred/da_light_grid.h"
#include "Layers/Vulkan/Deferred/da_air_lamps.h"
#include "Layers/Vulkan/Deferred/da_frame_pace.h"
#include "Layers/Vulkan/Deferred/da_rt.h"
#include "Layers/Vulkan/Backend/GpuTimers.h"
#include "Layers/Vulkan/Render/FrameMemory.h"
#include "Layers/Vulkan/Backend/StateManager/SamplerStateCache.h"
#include "LampShadows.h"

namespace xray::render
{
// r4_water_field.cpp: hands the level's baked water map to the GPU when the bake changes, which
// is once per level - not once per frame.
extern void da_water_field_update();

namespace
{
// Command lists are recorded truly in parallel: the G-buffer grass (a fifth of the render
// thread on a grassy level) goes to contexts of its own - one per batch of hw_Render - while the
// immediate one draws the level, and the lists execute exactly where the grass always drew.
// r2_mt_render 0 keeps it inline.
struct parallel_details
{
    struct batch
    {
        u32 context = R_dsgraph_structure::INVALID_CONTEXT_ID;
        TaskHandle task;
    };
    batch batches[CDetailManager::dump_count];
    u32 inline_dumps = 0; // batches no context was free for: the immediate context draws them
    bool started = false;
    bool cleared = false; // finish() executed lists: the immediate context lost its G-buffer targets

    void start()
    {
        CRender& r = RImplementation;
        if (!r.o.mt_render || !r.Details || !r.Details->HasRenderableDetails())
            return;
        started = true;
        // Read here: RCache touches the context bookkeeping, which is this thread's alone.
        const bool velocity = RCache.xforms.m_motion_pass;
        for (u32 i = 0; i < CDetailManager::dump_count; ++i)
        {
            const u32 id = r.alloc_context();
            if (id == R_dsgraph_structure::INVALID_CONTEXT_ID)
            {
                inline_dumps |= 1u << i;
                continue;
            }
            batches[i].context = id;
            const u32 dumps = 1u << i;
            batches[i].task = TaskScheduler->AddTask("grass: draw", [id, velocity, dumps] {
                CRender& render = RImplementation;
                CBackend& cmd_list = render.get_context(id).cmd_list;
                render.Target->phase_scene_begin_parallel(cmd_list, velocity);
                cmd_list.set_xform_view(Device.mView);
                cmd_list.set_xform_project(da_jitter_project(Device.mProject));
                cmd_list.xforms.set_VP_motion(da_vp_nojit(), da_vp_prev());
                SSManager.UseSceneBias(cmd_list.context_id, da_upscaler_active());
                render.Details->Render(cmd_list, false, nullptr, dumps);
                SSManager.UseSceneBias(cmd_list.context_id, false);
            });
        }
    }

    // Where the immediate context drew the grass: true when the parallel batches did instead.
    bool finish(CBackend& imm)
    {
        if (!started)
            return false;
        started = false;
        CRender& r = RImplementation;
        // Before the lists run: executing one leaves the immediate context without its targets.
        if (inline_dumps)
            r.Details->Render(imm, true, nullptr, inline_dumps);
        inline_dumps = 0;
        bool executed = false;
        for (batch& b : batches)
        {
            if (b.context == R_dsgraph_structure::INVALID_CONTEXT_ID)
                continue;
            TaskScheduler->Wait(b.task);
            r.get_context(b.context).cmd_list.submit();
            r.release_context(b.context);
            b.context = R_dsgraph_structure::INVALID_CONTEXT_ID;
            executed = true;
        }
        // ExecuteCommandList(..., FALSE) cleared the immediate context: its cached state goes too,
        // and the viewport comes back - the wallmarks set none of their own.
        if (executed)
        {
            imm.Invalidate();
            r.rmNormal(imm);
        }
        cleared = executed;
        return true;
    }

    // A frame left before the grass ran: its recordings are dropped, not left for the contexts'
    // next users.
    ~parallel_details()
    {
        for (batch& b : batches)
        {
            TaskScheduler->Wait(b.task);
            if (b.context == R_dsgraph_structure::INVALID_CONTEXT_ID)
                continue;
            gvk::CommandList* dropped = nullptr;
            const u32 context_id = RImplementation.get_context(b.context).cmd_list.context_id;
            if (gvk::Succeeded(HW.get_context(context_id)->FinishCommandList(FALSE, &dropped)))
                _RELEASE(dropped);
            RImplementation.release_context(b.context);
        }
    }
};

// Lights demoted by the shadow budget keep lighting the scene unshadowed for this frame
// only. bShadow is persistent game-visible light state, so it is restored on every exit
// path once the frame's light passes are done. Lights cannot be destroyed mid-Render(),
// which makes holding the pointers safe for the guard's lifetime.
struct demoted_shadow_guard
{
    xr_vector<light*> lights;

    ~demoted_shadow_guard()
    {
        for (light* L : lights)
            L->flags.bShadow = true;
    }
};
} // namespace

void CRender::RenderMenu()
{
    GPU_MARK(render_menu);
    UIRenderImpl.Flush();
    enter_frame_pass(FramePass::Menu);
    frame_target()->restore_scene();

    //	Globals
    RCache.set_CullMode(CULL_CCW);
    RCache.set_Stencil(FALSE);
    RCache.set_ColorWriteEnable();

    // While an upscaler runs the generic targets are render-sized: the menu takes the two
    // display-size targets of the upscale slot instead, so it stays sharp and pairs with the
    // base depth.
    const bool display_targets = da_upscaler_active() && frame_target()->s_menu_display && frame_target()->rt_PostDisplay &&
        frame_target()->rt_Upscaled;
    ref_rt& menu_image = display_targets ? frame_target()->rt_PostDisplay : frame_target()->rt_Generic_0;
    ref_rt& menu_distort = display_targets ? frame_target()->rt_Upscaled : frame_target()->rt_Generic_1;

    // Main Render
    {
        frame_target()->u_setrt(RCache, menu_image, nullptr, nullptr, frame_target()->rt_Base_Depth); // LDR RT
        RCache.ClearRT(menu_image, {});
        g_pGamePersistent->OnRenderPPUI_main(); // PP-UI
        UIRenderImpl.Flush();
    }
    // Distort
    {
        frame_target()->u_setrt(RCache, menu_distort, nullptr, nullptr, frame_target()->rt_Base_Depth); // Now RT is a distortion mask
        RCache.ClearRT(menu_distort, color_rgba(127, 127, 0, 127));
        g_pGamePersistent->OnRenderPPUI_PP(); // PP-UI
        UIRenderImpl.Flush();
    }

    // Actual Display
    frame_target()->u_setrt(RCache, Device.dwWidth, Device.dwHeight, frame_target()->get_base_rt(), nullptr, nullptr, frame_target()->get_base_zb());
    RCache.set_Shader(display_targets ? frame_target()->s_menu_display : frame_target()->s_menu);
    RCache.set_Geometry(frame_target()->g_menu);

    Fvector2 p0, p1;
    u32 Offset;
    u32 C = color_rgba(255, 255, 255, 255);
    float _w = float(Device.dwWidth);
    float _h = float(Device.dwHeight);
    float d_Z = EPS_S;
    float d_W = 1.f;
    p0.set(.5f / _w, .5f / _h);
    p1.set((_w + .5f) / _w, (_h + .5f) / _h);

    FVF::TL* pv = (FVF::TL*)RImplementation.Vertex.Lock(4, frame_target()->g_menu->vb_stride, Offset);
    pv->set(EPS, float(_h + EPS), d_Z, d_W, C, p0.x, p1.y);
    pv++;
    pv->set(EPS, EPS, d_Z, d_W, C, p0.x, p0.y);
    pv++;
    pv->set(float(_w + EPS), float(_h + EPS), d_Z, d_W, C, p1.x, p1.y);
    pv++;
    pv->set(float(_w + EPS), EPS, d_Z, d_W, C, p1.x, p0.y);
    pv++;
    RImplementation.Vertex.Unlock(4, frame_target()->g_menu->vb_stride);
    RCache.Render(gvk::PT_TRIANGLELIST, Offset, 0, 4, 0, 2);
    enter_frame_pass(FramePass::Count);
}

// The marks the level was built with are faces lying on its surface: a nearer depth and an eye moved forward lift them off
// it.
static void render_level_wallmarks(R_dsgraph_structure& dsgraph)
{
    CBackend& cmd_list = dsgraph.cmd_list;
    Fmatrix project = da_jitter_project(Device.mProject);
    project.c.z -= ps_r__WallmarkSHIFT;
    Fvector eye;
    eye.mad(Device.vCameraPosition, Device.vCameraDirection, ps_r__WallmarkSHIFT_V);
    Fmatrix view;
    view.build_camera_dir(eye, Device.vCameraDirection, Device.vCameraTop);

    frame_target()->phase_wallmarks();
    cmd_list.set_xform_world(Fidentity);
    cmd_list.set_xform_view(view);
    cmd_list.set_xform_project(project);
    dsgraph.render_wmarks();
    cmd_list.set_xform_view(Device.mView);
    cmd_list.set_xform_project(da_jitter_project(Device.mProject));
}

void CRender::Render()
{
    GPU_MARK(CRender_Render);

    rmNormal(RCache);

    IMainMenu* pMainMenu = g_pGamePersistent ? g_pGamePersistent->m_pMainMenu : nullptr;
    bool bMenu = pMainMenu ? pMainMenu->CanSkipSceneRendering() : false;

    // XXX: do we need to handle case when there is level, but HUD isn't loaded yet?
    // if (!(g_pWorld && g_hud) || bMenu)
    if (!g_pWorld || bMenu)
    {
        frame_target()->u_setrt(RCache, Device.dwWidth, Device.dwHeight, frame_target()->get_base_rt(), nullptr, nullptr, frame_target()->get_base_zb());
        return;
    }

    // From here to the upscale in phase_combine the scene draws at the render size, with the
    // scene's own texture LOD bias while an upscaler runs (da_temporal.h). Every way out of the
    // frame returns to the display stage.
    struct scene_stage_guard
    {
        scene_stage_guard()
        {
            da_stage_scene(true);
            if (da_upscaler_active())
                SSManager.UseSceneBias(RCache.context_id, true);
        }
        ~scene_stage_guard()
        {
            // No shading rate leaves the scene stage.
            da_vrs_reset(RCache);
            da_stage_scene(false);
            SSManager.UseSceneBias(RCache.context_id, false);
        }
    } scene_stage;

    auto& dsgraph = get_imm_context();

    //*******
    // Sync point. Ahead of the GPU timers' frame: the event submits what was recorded so
    // far, and a frame timestamp riding with it would count the GPU idling until the frame's own work
    // arrives (what reads the frame's times compares it with the main thread's, da_frame_pace.h).
    da_frame_pace_limit(BasicStats.WaitS);
    q_sync_point.End();

    GpuTimers.FrameBegin();
    enter_frame_pass(FramePass::GBuffer);
    frame_target()->begin_exposure();
    // The wetness of the ground, ahead of every pass whose constants tell of it, what the blasts, anomalies and rotors do
    // to the plants, ahead of everything that bends one, the sky of the moment, ahead of everything that reflects it, and
    // the haze, which takes its colour from the sky.
    {
        CGpuTimerScope gpu_prep(CGpuTimers::Prep);
        da_ground_wet_run(RCache);
        da_wind_local_run(RCache);
        da_sky_run(RCache);
        CGpuTimerScope gpu_haze(CGpuTimers::Haze);
        da_haze_run(RCache);
    }
    // The effects' particles of this frame, before any view draws them and while the last frame's geometry is still there.
    {
        CGpuTimerScope gpu_prep(CGpuTimers::Prep);
        Effects.Expand(RCache);
    }

    // The season's ground window, snow depth and the blades' tiles and push field, in this order: the snow sits on
    // the window, the blades read both (da_grass_frame_prepare waits for the detail calc task). The blades
    // themselves grow in the G-buffer stage, against its depth (render_details). The prints in ground without snow
    // stand on their own.
    {
        CGpuTimerScope gpu_snow(CGpuTimers::SnowPrep);
        da_ground_frame_prepare(RCache);
        da_snow_frame_prepare(RCache);
        da_prints_frame_prepare(RCache);
    }
    {
        CGpuTimerScope gpu_grass_gen(CGpuTimers::GrassGen);
        da_grass_frame_prepare(RCache);
    }
    // The vegetation's frame (the trees and the bushes) is built in Calculate, before the sun and rain passes that draw it;
    // its bends here, on the immediate context, ahead of every list that draws it (each population under its timer).
    da_veg_bend(RCache);
    // The billboards' bakes (the trees' atlas, the stock path's level_lods) before any list draws them.
    da_trees_bake_frame(RCache);

    r_main.sync();
    da_impostors_frame(RCache);

    da_rt_frame_scene(RCache);
    // What the main view listed, in one go before its first pass opens.
    skinning_flush();

    {
        CGpuTimerScope gpu_scene_prep(CGpuTimers::ScenePrep);
        // The cluster hierarchy's frame: a finished build to the GPU, the frame's pools empty (before any view culls).
        da_clusters_frame_begin(RCache);
        da_ui_picture_frame();
        frame_target()->phase_scene_prepare();
    }

    // The first-person body goes in only after scene building has finished.
    if (g_pWorld->pHUD)
    {
        dsgraph.o.phase = PHASE_NORMAL;
        dsgraph.r_pmask(true, true, true);
        dsgraph.add_viewer_parts(g_pWorld->pHUD->Body_Parts());
    }

    //******* Main render
    GpuTimers.Begin(CGpuTimers::Scene);
    // The G-buffer grass, once per frame, the mesh/vertex A/B tool around it: the stock detail
    // cards, then the blades, then the near snow grid over both (contract order, before
    // phase_scene_end).
    parallel_details details_job;
    const auto render_hands = [&](bool among_things) {
        CGpuTimerScope gpu_hud(CGpuTimers::SceneHud);
        dsgraph.render_hud(among_things);
    };
    const bool hands_among_things = g_pWorld->pHUD && g_pWorld->pHUD->Hands_Among_Things();
    const auto render_details = [&] {
        // The voxel terrain: after the buildings that hide it, before all that stands on it.
        da_voxel_render_gbuffer(dsgraph.cmd_list);
        // The trees and the bushes and their far billboards first (each under its own GPU timer), the grass after
        // them: their trunks and crowns hide the grass behind them from its pixel shaders, as the stock trees drawn with
        // the level did (drawn after the grass, the plants cost it a millisecond).
        da_veg_render_gbuffer(dsgraph.cmd_list);
        // After all that may hide them.
        if (hands_among_things)
            render_hands(true);
        // The blades grow against the depth all of it left: what a wall, a fence or a barrel hides grows no blade.
        {
            CGpuTimerScope gpu_grass_gen(CGpuTimers::GrassGen);
            da_grass_generate(dsgraph.cmd_list);
        }
        {
            CGpuTimerScope gpu_grass(CGpuTimers::Grass);
            if (!details_job.finish(dsgraph.cmd_list) && Details)
                Details->Render(dsgraph.cmd_list, true);
            // The executed lists left the immediate context without the G-buffer, and the blades and
            // the snow grid draw on that context: the targets come back only when one of them draws.
            if (details_job.cleared && (da_grass_active() || da_snow_active()))
                frame_target()->phase_scene_begin_parallel(dsgraph.cmd_list, dsgraph.cmd_list.xforms.m_motion_pass);
            da_grass_render_gbuffer(dsgraph.cmd_list);
        }
        CGpuTimerScope gpu_snow(CGpuTimers::SnowGrid);
        da_snow_render_grid(dsgraph.cmd_list);
    };
    {
        GPU_MARK(DEFER_SCENE);
        // The main view's clusters culled before its targets are set (da_clusters.h).
        {
            CGpuTimerScope gpu_cull(CGpuTimers::SceneCull);
            da_clusters_cull(dsgraph, da_clusters_main_view());
        }
        {
            CGpuTimerScope gpu_targets(CGpuTimers::SceneTargets);
            frame_target()->phase_scene_begin();
        }
        details_job.start();
        dsgraph.render_graph(0);
        if (!hands_among_things)
            render_hands(false);
        {
            CGpuTimerScope gpu_lods(CGpuTimers::SceneLods);
            dsgraph.render_lods(true, true);
        }
        render_details();
        CGpuTimerScope gpu_targets(CGpuTimers::SceneTargets);
        frame_target()->phase_scene_end();
    }

    GpuTimers.End(CGpuTimers::Scene);

    //******* The lamps in sight, and which of them get shadow maps
    demoted_shadow_guard demoted;
    {
        GPU_MARK(DEFER_LAMPS);
        light_Package& LP = Lights.package;
        Lamps.cull(LP, [](const light& lamp) { return da_air_lamp(lamp, lamp.flags.bShadow).gain > 0.f; });

        // Keep only the most prominent shadow-map faces and demote the rest to unshadowed
        // lighting for this frame. Per face, not per lamp group - exact reference behavior:
        // the unit is scene passes, and a demoted face keeps lighting through the cheap
        // path. 0 keeps the unlimited behavior.
        if (ps_r__light_shadow_budget > 0 && LP.v_shadowed.size() > size_t(ps_r__light_shadow_budget))
        {
            const Fvector eye = Device.vCameraPosition;

            // Privileged sources (the actor's torch, see set_never_demote) go first and do
            // not spend the budget. stable_partition keeps the order of the rest, otherwise
            // the hysteresis below would compare a different set every frame.
            const auto first_ordinary = std::stable_partition(LP.v_shadowed.begin(), LP.v_shadowed.end(),
                [](const light* L) { return !!L->flags.bNeverDemote; });
            const size_t privileged = size_t(first_ordinary - LP.v_shadowed.begin());
            const size_t budget = privileged + size_t(ps_r__light_shadow_budget);

            // The budget goes to the nearest sources, measured to the edge of the lit area
            // (distance - radius): a lamp the camera stands inside scores negative and wins.
            // One-sided hysteresis in the same units - a face that held a slot last frame
            // keeps an advantage - so near-equal lamps do not swap
            // shadows on every small camera move. Pointers are compared, never dereferenced,
            // so a source deleted between frames is safe.
            static xr_vector<const light*> s_prev_shadowed;

            const auto kept_last_frame = [](const light* L)
            {
                return std::find(s_prev_shadowed.begin(), s_prev_shadowed.end(), L) != s_prev_shadowed.end();
            };
            const auto score = [&](const light* L) // lower is more important
            {
                const float base = L->position.distance_to(eye) - L->range;
                return kept_last_frame(L) ? base - _max(g_lamp_shadows->keeps, L->range * g_lamp_shadows->keeps_range) : base;
            };

            const bool over_budget = LP.v_shadowed.size() > budget;
            if (over_budget)
            {
                std::partial_sort(first_ordinary, LP.v_shadowed.begin() + budget, LP.v_shadowed.end(),
                    [&score](const light* a, const light* b) { return score(a) < score(b); });
            }

            for (size_t i = over_budget ? budget : LP.v_shadowed.size(); i < LP.v_shadowed.size(); ++i)
            {
                light* L = LP.v_shadowed[i];

                // bShadow MUST clear: accum_spot reads it and would sample shadow-atlas
                // coordinates nobody computed for a demoted light. Restored by the guard.
                L->flags.bShadow = false;
                demoted.lights.push_back(L);

                // Everything demoted goes to v_spot, OMNIPART faces included: accum_spot has
                // an explicit OMNIPART branch, and the engine calls compute_xf_spot for
                // v_spot entries, while accum_point would treat the open wedge as a closed
                // sphere and smear light across the screen. Real POINTs never appear in
                // v_shadowed; the branch is a guard only.
                if (L->flags.type == IRender_Light::POINT)
                    LP.v_point.push_back(L);
                else
                    LP.v_spot.push_back(L);
            }
            if (over_budget)
                LP.v_shadowed.resize(budget);

            s_prev_shadowed.assign(LP.v_shadowed.begin(), LP.v_shadowed.end());
        }

        // stats
        Stats.l_shadowed = u32(LP.v_shadowed.size());
        Stats.l_unshadowed = u32(LP.v_point.size() + LP.v_spot.size());
        Stats.l_total = Stats.l_shadowed + Stats.l_unshadowed;

        LP.sort();
    }

    if (g_pWorld->pHUD && g_pWorld->pHUD->RenderActiveItemUIQuery())
    {
        CGpuTimerScope gpu_wallmarks(CGpuTimers::Wallmarks);
        frame_target()->phase_wallmarks();
        dsgraph.render_hud_ui();
    }

    // The marks project onto it, and every pass from here on tells the first-person pixels by it (da_first_person.h).
    {
        CGpuTimerScope gpu_depth(CGpuTimers::DepthCopy);
        frame_target()->copy_depth(RCache);
    }

    {
        GPU_MARK(DEFER_WALLMARKS);
        CGpuTimerScope gpu_wallmarks(CGpuTimers::Wallmarks);
        BasicStats.Wallmarks.Begin();
        render_level_wallmarks(dsgraph);
        da_decals_draw(RCache);
        frame_target()->phase_wallmarks();
        BasicStats.Wallmarks.End();
    }

    {
        CGpuTimerScope gpu_occlusion(CGpuTimers::Occlusion);
        Lamps.test(RCache);
    }

    enter_frame_pass(FramePass::Rain);
    r_rain.sync();
    da_rain_sheet_run(RCache);

    // The snow layer rewrites the G-buffer over every opaque surface, the rain's wet look included.
    enter_frame_pass(FramePass::Snow);
    {
        CGpuTimerScope gpu_snow(CGpuTimers::SnowLayer);
        da_snow_apply_layer(RCache);
    }

    // The water field and the ripple sim come first: the sun accumulation reads the field for
    // its caustics and the forward water surface reads both, so both have to hold this frame's
    // state before either of those runs. The field call is a handful of compares once the
    // level's bake has landed.
    da_water_field_update();
    {
        CGpuTimerScope gpu_ripple(CGpuTimers::Ripple);
        frame_target()->phase_water_ripple();
    }
    // The visor is read at the very end of the frame, in the combine, but its field is stepped
    // here with the other fixed-step simulations: one place in the frame owns the clock.
    {
        CGpuTimerScope gpu_visor(CGpuTimers::Visor);
        frame_target()->phase_visor_drops();
    }

    // The cloud deck field for this frame: the sun passes below shade the ground with it, the
    // shafts march through it, and the deck itself is drawn from it in combine.
    {
        CGpuTimerScope gpu_cloud_map(CGpuTimers::CloudMap);
        frame_target()->phase_cloud_map();
    }
    {
        CGpuTimerScope gpu_march(CGpuTimers::CloudsMarch);
        frame_target()->phase_clouds_march();
    }

    // Before the sun accumulation: the traced sun shadow it reads, then the frame's shading rates.
    enter_frame_pass(FramePass::RtSun);
    da_rt_sun_pass(RCache);
    da_vrs_rate_pass(RCache);
    enter_frame_pass(FramePass::Lights);

    // Directional light - fucking sun
    {
        GPU_MARK(DEFER_SUN);
        CGpuTimerScope gpu_sun(CGpuTimers::Sun);
        Stats.l_visible++;
        {
            CGpuTimerScope gpu_flash(CGpuTimers::FlashMap);
            r_flash.sync();
        }
        r_sun.sync();
        // Between the cascades and the ambient blend the accumulator holds the sun term and
        // nothing else, which is the only point where the first-person self-shadow can be
        // applied to sunlight alone.
        {
            CGpuTimerScope gpu_hud_shadow(CGpuTimers::SunHudShadow);
            render_hud_shadow();
        }
        frame_target()->phase_flash(dsgraph.cmd_list);
        {
            CGpuTimerScope gpu_blend(CGpuTimers::SunBlend);
            frame_target()->accum_direct_blend(dsgraph.cmd_list);
        }
        // A frame without the sun's pass (a moonless night): the froxel volume still carries the player's torch.
        if (!frame_target()->froxels_ran())
        {
            CGpuTimerScope gpu_froxels(CGpuTimers::SunFroxels);
            frame_target()->phase_froxel_air(dsgraph.cmd_list, false);
        }
    }

    {
        GPU_MARK(DEFER_SELF_ILLUM);
        CGpuTimerScope gpu_emissive(CGpuTimers::Emissive);
        frame_target()->phase_accumulator(dsgraph.cmd_list);
        // Render emissive geometry, stencil - write 0x0 at pixel pos
        dsgraph.cmd_list.set_xform_project(da_jitter_project(Device.mProject));
        dsgraph.cmd_list.set_xform_view(Device.mView);
        // Stencil - write 0x1 at pixel pos -
        dsgraph.cmd_list.set_Stencil(TRUE, gvk::CMP_ALWAYS, 0x01, 0xff, 0xff,
            gvk::LEGACY_STENCILOP_KEEP, gvk::LEGACY_STENCILOP_REPLACE, gvk::LEGACY_STENCILOP_KEEP);
        dsgraph.cmd_list.set_CullMode(CULL_CCW);
        dsgraph.cmd_list.set_ColorWriteEnable();
        dsgraph.render_emissive();
    }

    GpuTimers.Begin(CGpuTimers::Lights);
    // The lamps round the camera for what is lit in the world and not on the screen, before the package is consumed.
    da_light_grid_build(dsgraph.cmd_list, Lights.package);
    {
        GPU_MARK(DEFER_LIGHT);
        render_lights(Lights.package);
    }
    // The light in the air, every light in its volume.
    {
        CGpuTimerScope gpu_fog(CGpuTimers::LightFog);
        frame_target()->phase_froxel_apply(dsgraph.cmd_list);
    }
    GpuTimers.End(CGpuTimers::Lights);

    // Postprocess
    {
        GPU_MARK(DEFER_LIGHT_COMBINE);
        GpuTimers.Begin(CGpuTimers::Combine);
        frame_target()->phase_combine();
        GpuTimers.End(CGpuTimers::Combine);
    }

    // r__screenshot_every N: the finished 3D frame, before the HUD and the stats text, so a
    // hidden-desktop QA run can hand back what it rendered.
    if (ps_r__screenshot_every > 0 && (Device.dwFrame % u32(ps_r__screenshot_every)) == 0)
        Screenshot(SM_NORMAL);

    // Frame generation: the hudless copy of this finished 3D frame and the backend's Prepare,
    // before the UI goes on the back buffer.
    {
        CGpuTimerScope gpu_framegen(CGpuTimers::FrameGen);
        da_framegen_frame();
    }

    GpuTimers.FrameEnd();
    // r__gpu_log N: write the pass timings to the log every N frames. This is how a QA probe
    // reads GPU cost back - the stats HUD never reaches the log.
    if (ps_r__gpu_log > 0 && GpuTimers.valid() && (Device.dwFrame % u32(ps_r__gpu_log)) == 0)
        GpuTimers.LogLine();

    // After the frame's own span (CGpuTimers::After), on the frames that log.
    CGpuTimerScope gpu_hzb(CGpuTimers::AfterHzb);
    // This frame's view-projections become the previous ones of the next frame's motion vectors.
    da_temporal_frame_end();
    // The frame's last depth pyramid, the next frame's previous one (the cluster hierarchy's first pass).
    da_hzb_keep_previous(RCache);

    VERIFY(dsgraph.mapDistort.empty() && dsgraph.mapHUDDistort.empty());
}

void CRender::render_forward()
{
    auto& dsgraph = get_imm_context();

    //******* Main render - second order geometry (the one, that doesn't support deffering)
    //.todo: should be done inside "combine" with estimation of of luminance, tone-mapping, etc.
    {
        //	Igor: we don't want to render old lods on next frame.
        dsgraph.mapLOD.clear();
        {
            CGpuTimerScope gpu_level(CGpuTimers::FwdLevel);
            dsgraph.render_graph(1); // normal level, secondary priority
            dsgraph.PortalTraverser.fade_render(); // faded-portals
        }
        {
            CGpuTimerScope gpu_sorted(CGpuTimers::FwdSorted);
            dsgraph.render_sorted(); // strict-sorted geoms
        }
        CGpuTimerScope gpu_rain(CGpuTimers::FwdRain);
        da_rain_sheet_draw(RCache);
        da_far_lights_draw(RCache);
        env::services().RenderLast(); // thunder-bolts
    }
}

// Перед началом рендера мира --#SM+#--
void CRender::BeforeWorldRender()
{
    UIRenderImpl.Flush();

    // 3D PDA: rasterize the PDA dialog into $user$ui before any world pass runs. This spot is
    // deliberate (docs/dead-air/PDA_3D.md): it is outside the parallel
    // context window (the UI locks the shared dynamic VB that r_sun/r_rain contexts also
    // lock), it does not freeze under the pause menu the way a pass inside Render() would,
    // and no scene target is bound yet.
    if (!g_pWorld || !g_pWorld->pHUD || !Target)
        return;

    // The HUD side decides whether anything wants the texture this frame (PDA shown, 3D
    // presenter active or debug forced) - the early-out keeps the pass free when idle.
    if (!g_pWorld->pHUD->RenderPdaScreenUIQuery())
        return;

    // Lazy target: allocated on the first frame anything actually wants it, so installs
    // without the 3D PDA data never pay the VRAM. Survives until device reset like every
    // other member target; recreated here afterwards the same way.
    if (!frame_target()->rt_ui)
    {
        frame_target()->rt_ui.create(r2_RT_ui, Device.dwWidth, Device.dwHeight, gvk::FMT_A8R8G8B8, 1);
        if (!frame_target()->rt_ui)
            return;
    }

    GPU_MARK(render_pda_screen_ui);
    frame_target()->u_setrt(RCache, frame_target()->rt_ui, nullptr, nullptr, (gvk::DepthStencilView*)nullptr);
    // u_setrt does NOT reset the viewport state helpers - rmNormal reads the size the last
    // u_setrt wrote (the same two lines IX-Ray had to add to their pass after the fact).
    rmNormal(RCache);
    RCache.ClearRT(frame_target()->rt_ui, color_rgba(0, 0, 0, 255));
    g_pWorld->pHUD->RenderPdaScreenUI();
    UIRenderImpl.Flush();
    // Hand the backbuffer back so whatever runs before the scene phases sees the same state
    // RenderMenu leaves behind.
    frame_target()->u_setrt(RCache, Device.dwWidth, Device.dwHeight, frame_target()->get_base_rt(), nullptr, nullptr, frame_target()->get_base_zb());
    rmNormal(RCache);
}

} // namespace xray::render
