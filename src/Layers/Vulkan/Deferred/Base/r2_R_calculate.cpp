#include "stdafx.h"

#include "xrCore/Tuning.h"
#include "xrEngine/CustomHUD.h"
#include "xrCore/Threading/TaskManager.hpp"
#include "Layers/Vulkan/Render/da_clusters.h"
#include "Layers/Vulkan/Render/da_grass_blades.h"
#include "Layers/Vulkan/Render/da_veg.h"
#include "Layers/Vulkan/Render/da_voxel.h"
#include "Layers/Vulkan/Render/da_wind_local.h"
#include "Layers/Vulkan/Render/da_reeds.h"
#include "Layers/Vulkan/Deferred/da_rt.h"
#include "Layers/Vulkan/Deferred/da_particle_light.h"
#include "LampShadows.h"

namespace xray::render
{
float g_fSCREEN;

// configs\engine\size_on_screen.ltx
struct SizeOnScreen
{
    float view_angle, widest_angle, relief_range;
    std::array<float, 2> relief_screen;

    void Read(const Tuning::Section& in)
    {
        in(view_angle, "view_angle", 1.f);
        in(widest_angle, "widest_angle", 1.f);
        in(relief_range, "relief_range", EPS);
        in(relief_screen, "relief_screen", 1.f, 16384.f);
    }
};
static const Tuning::Table<SizeOnScreen> g_size_on_screen{"engine_size_on_screen"};

extern float r_dtex_range;
extern float r_ssaDISCARD;
extern float r_ssaVEG_DISCARD;
extern float r_ssaDONTSORT;
extern float r_ssaLOD_A;
extern float r_ssaLOD_B;
extern float r_ssaHZBvsTEX;
extern float r_ssaGLOD_start, r_ssaGLOD_end;

extern int ps_r2_mt_calculate;
extern int ps_r2_mt_render;


//-----
void render_main::init()
{
    // The main view culls on the main thread on purpose. The sibling engine measured the
    // task-queue path: waiting on the queued visibility task cost 0.63 ms against 0.34 ms of
    // actual culling work, while the waiting main thread stole 2-3 tasks between thousands of
    // idle spins. Doing it inline removed the wait entirely (render 3.77 -> 3.64 ms there) and
    // the sun cascades and rain still cull in parallel and overlap this work.
    o.mt_calc_enabled = false;
    o.mt_draw_enabled = false; // always on imm context
    o.active = true; // always active
}

void render_main::calculate()
{
    auto& dsgraph_main = RImplementation.get_imm_context();

    dsgraph_main.o.phase = CRender::PHASE_NORMAL;
    dsgraph_main.r_pmask(true, true, true); // enable priority "0,1",+ capture wmarks
    dsgraph_main.o.use_hom = true;
    dsgraph_main.o.is_main_pass = true;
    dsgraph_main.o.sector_id = RImplementation.last_sector_id;
    dsgraph_main.o.portal_traverse_flags =
        CPortalTraverser::VQ_HOM | CPortalTraverser::VQ_SSA | CPortalTraverser::VQ_FADE;
    dsgraph_main.o.spatial_by_distance = true;
    dsgraph_main.o.spatial_types = STYPE_RENDERABLE | STYPE_LIGHTSOURCE;
    dsgraph_main.o.view_pos = Device.vCameraPosition;
    dsgraph_main.o.xform = Device.mFullTransform;
    dsgraph_main.o.view_frustum = RImplementation.ViewBase;
    dsgraph_main.o.mt_calculate = o.mt_calc_enabled;

    dsgraph_main.build_subspace();
}

void render_main::render()
{
    // TODO
}

//-----

void CRender::Calculate()
{
    const Prof::Zone zone("what is seen");
    // The cluster hierarchy's frame (da_clusters.h): before any view culls - the sun's cascades may from the task run below.
    da_clusters_frame_prepare();
    // A changed r__trees: the stock bushes and trees leave or rejoin their hierarchies before the views walk them.
    da_veg_apply_switch();
    // ... and r__reeds, the stock reeds.
    da_reeds_apply_switch();
    // The level's pieces come and go here too, before any view walks the sector roots (r2_loader.cpp).
    if (HasPieces())
        PiecesFrame();

    // Transfer to global space to avoid deep pointer access
    //
    // The fov term keeps pixel coverage constant: a wider view makes everything smaller on
    // screen, so lods and discards move closer. The reference tuned its art and thresholds at
    // fov 75 (its default, widest_angle; the slider stopped at 90), and above that point the same formula
    // starts deleting bushes and props the player still plainly sees - the "objects vanish at
    // a small distance" reports, all from fov 85-90 configs. The factor is therefore pinned at
    // the reference tuning point: up to 75 both engines agree bit for bit, beyond it the
    // thresholds stay at the reference experience instead of shrinking further.
    float fov_factor = _sqr(g_size_on_screen->view_angle / _min(Device.fFOV, g_size_on_screen->widest_angle));
    g_fSCREEN = float(frame_target()->get_width(RCache) * frame_target()->get_height(RCache)) * fov_factor * (EPS_S + ps_r__LOD);
    r_ssaDISCARD = _sqr(ps_r__ssaDISCARD) / g_fSCREEN;
    r_ssaVEG_DISCARD = _sqr(ps_r__vegDISCARD) / g_fSCREEN;
    r_ssaDONTSORT = _sqr(ps_r__ssaDONTSORT / 3) / g_fSCREEN;
    r_ssaLOD_A = _sqr(ps_r2_ssaLOD_A / 3) / g_fSCREEN;
    r_ssaLOD_B = _sqr(ps_r2_ssaLOD_B / 3) / g_fSCREEN;
    r_ssaGLOD_start = _sqr(ps_r__GLOD_ssa_start / 3) / g_fSCREEN;
    r_ssaGLOD_end = _sqr(ps_r__GLOD_ssa_end / 3) / g_fSCREEN;
    r_ssaHZBvsTEX = _sqr(ps_r__ssaHZBvsTEX / 3) / g_fSCREEN;
    const std::array<float, 2>& relief_screen = g_size_on_screen->relief_screen;
    r_dtex_range = g_size_on_screen->relief_range * g_fSCREEN / (relief_screen[0] * relief_screen[1]);

    // Configure
    o.distortion    = o.distortion_enabled;
    o.mt_calculate  = ps_r2_mt_calculate > 0;
    o.mt_render     = ps_r2_mt_render > 0;

    // Render draws no scene under such a menu and would never sync the rain and sun passes.
    if (IMainMenu* menu = g_pGamePersistent->m_pMainMenu; menu && menu->CanSkipSceneRendering())
        return;

    auto& dsgraph_main = get_imm_context();

    // Detect camera-sector
    if (last_sector_id == IRender_Sector::INVALID_SECTOR_ID ||
        !Device.vCameraPositionSaved.similar(Device.vCameraPosition, EPS_L))
    {
        const auto sector_id = dsgraph_main.sector_of(Device.vCameraPosition);
        if (sector_id != IRender_Sector::INVALID_SECTOR_ID)
        {
            if (sector_id != last_sector_id)
                g_pGamePersistent->OnSectorChanged(sector_id);

            last_sector_id = sector_id;
        }
    }

    dsgraph_main.refresh_sectors();
    // Which of the level's leaves are within their draw distance, for every view of the frame.
    Statics.frame(dsgraph_main.Sectors);

    //
    Lights.Update();

    // Check if we touch some light even trough portal
    static xr_vector<ISpatial*> spatial_lights;
    g_pGamePersistent->SpatialSpace.q_sphere(spatial_lights, STYPE_LIGHTSOURCE, Device.vCameraPosition, EPS_L);
    const auto add_spatial_light = [&](ISpatial* spatial)
    {
        const auto& spatialData = spatial->GetSpatialData();
        if (!spatialData.place.known())
            return; // disassociated from S/P structure

        VERIFY(spatialData.type & STYPE_LIGHTSOURCE);
        // lightsource
        light* L = (light*)spatial->dcast_Light();
        VERIFY(L);
        Lights.add_light(L);
    };
    for (auto spatial : spatial_lights)
        add_spatial_light(spatial);

    // Keep nearby local shadows alive while their source crosses the viewport edge.
    g_pGamePersistent->SpatialSpace.q_sphere(
        spatial_lights, STYPE_LIGHTSOURCE, Device.vCameraPosition, g_lamp_shadows->behind);
    for (auto spatial : spatial_lights)
    {
        light* L = (light*)spatial->dcast_Light();
        VERIFY(L);
        if (!L->flags.bShadow || (L->flags.type != IRender_Light::POINT && L->flags.type != IRender_Light::SPOT))
            continue;

        add_spatial_light(spatial);
    }

    TaskScheduler->Wait(ProcessHOMTask);

    // The first person is told before any graph is built: creating the shadow caster's model and refreshing the actor's
    // pose must stay on the main thread, outside the parallel passes.
    if (g_pWorld && g_pWorld->pHUD)
        g_pWorld->pHUD->Tell_Scene(ps_r__actor_shadow != 0);

    r_main.init();
    r_sun.init();
    r_sun.place();
    r_rain.init();
    r_flash.init();

    // The plants' pick of the frame beside the main view's walk (da_veg.h).
    da_wind_local_begin();
    da_veg_frame_begin();

    // Main calc
    BasicStats.Culling.Begin();
    {
        r_main.run();
    }
    BasicStats.Culling.End();
    // The replaced reeds' billboards past the blades' radius, into the main view's LOD list.
    da_reeds_frame(dsgraph_main);

    // Work for the workers ahead of the wait for the vegetation below, which spins on whatever is in the queue: the
    // blades' tiles and the ray tracing's moving objects (the main view's walk has posed them).
    da_grass_frame_ensure_latch();
    da_rt_frame_collect();
    // Everything the sun cascades draw of the plants and the blades is ready before r_sun.run(): with the
    // multithreaded draw its task draws the cascades on a worker while Render has not begun. The plants' frame
    // built in Render came after it now and then (a bush's whole shadow off for a frame); the blades' latch is
    // normally taken before Calculate, but not in a frame without the detail manager's update (a save's
    // screenshot under the menu).
    da_veg_frame_prepare(RCache);
    // The voxel terrain's chunks of the frame, for the same reason.
    da_voxel_frame(RCache);
    // The ground and the torch of the froxel volume, read by the far cascade's recording.
    da_froxel_capture();

    // Rain calc
    r_rain.run();

    // A discharge's calc
    r_flash.run();

    // Sun calc
    r_sun.run();
}
} // namespace xray::render
