#include "stdafx.h"

#include "xrCore/Tuning.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/env/EnvironmentFrame.h"
#include "Layers/Vulkan/Render/da_rain_sheet.h"
#include "Layers/Vulkan/Render/da_veg.h"
#include "Layers/Vulkan/Render/da_voxel.h"

namespace xray::render
{
namespace
{
// configs\engine\rain_shelter.ltx
struct RainShelter
{
    // How far the camera walks before the square is laid round it again: the static geometry of the square is drawn anew
    // then and at no other time.
    float walk, climb;
    u32 refresh, held;
    float least_wet; // as rain_patch_normal.ps has it

    void Read(const Tuning::Section& in)
    {
        in(walk, "walk", 0.f);
        in(climb, "climb", 0.f);
        in(refresh, "refresh");
        in(held, "held");
        in(least_wet, "least_wet");
    }
};
const Tuning::Table<RainShelter> g_rain_shelter{"engine_rain_shelter"};

// Straight down on the square: x stays, z is the map's up, the depth grows with the way down.
Fmatrix rain_view(const Fvector& middle, float half)
{
    Fmatrix m;
    m.identity();
    m.i.x = 1.f / half;
    m.j.y = 0.f;
    m.k.y = 1.f / half;
    m.k.z = 0.f;
    m.j.z = -1.f / g_sky_map_rain->depth;
    m.c.x = -middle.x / half;
    m.c.y = -middle.z / half;
    m.c.z = (middle.y + g_sky_map_rain->above) / g_sky_map_rain->depth;
    return m;
}
} // namespace

void render_rain::forget()
{
    square.laid = false;
    trees.clear();
}

void render_rain::hold_maps(bool wanted)
{
    CRenderTarget& T = *frame_target();
    if (wanted)
    {
        wanted_at = Device.dwTimeContinual;
        if (T.rt_smap_rain)
            return;
        const u32 size = RImplementation.o.rain_smapsize;
        T.rt_smap_rain.create(r2_RT_smap_rain, size, size, RImplementation.o.smap_format);
        T.rt_smap_rain_static.create(r2_RT_smap_rain_static, size, size, RImplementation.o.smap_format);
        T.rt_smap_rain_cover.create(r2_RT_smap_rain_cover, size, size, RImplementation.o.smap_format);
    }
    else
    {
        if (!T.rt_smap_rain || Device.dwTimeContinual - wanted_at < g_rain_shelter->held)
            return;
        T.rt_smap_rain.destroy();
        T.rt_smap_rain_static.destroy();
        T.rt_smap_rain_cover.destroy();
    }
    forget();
}

void render_rain::init()
{
    // (Snow wets nothing; what falls asks for the map in either season.)
    const bool was_wet = wet;
    const auto near_is_wet = [] {
        const env::GroundWet most = env::frame().wet.MostWithin(Device.vCameraPosition, ps_r3_dyn_wet_surf_far);
        return std::max({most.film, most.soak, most.pool}) >= g_rain_shelter->least_wet;
    };
    wet = ps_r2_ls_flags.test(R3FLAG_DYN_WET_SURF) && env::frame().wet.look >= EPS_L && near_is_wet();
    o.active = false;
    const bool wanted = wet || da_rain_sheet_falls();
    hold_maps(wanted);
    if (!wanted)
        return;

    // The square holds the radius the wet look fades over and the drops with the ways they came down, wherever the
    // camera stands inside its guard.
    const Fvector& eye = Device.vCameraPosition;
    const float walk = g_rain_shelter->walk;
    const float half = std::max(ps_r3_dyn_wet_surf_far, da_rain_sheet_reach()) + walk;
    const float texel = 2.f * half / float(RImplementation.o.rain_smapsize);
    const bool inside = square.laid && fsimilar(square.half, half) && _abs(eye.x - square.middle.x) <= walk &&
        _abs(eye.z - square.middle.z) <= walk &&
        _abs(eye.y - square.middle.y) <= g_sky_map_rain->above * g_rain_shelter->climb;
    // (While the ground only dries, what has kept it dry is what stood there when the rain ended.)
    const bool falls = env::frame().weather.rain_density >= EPS_L || da_rain_sheet_falls();
    if (inside && (was_wet || !wet) && (!falls || Device.dwTimeContinual - drawn_at < g_rain_shelter->refresh))
        return;

    o.active = true;
    o.mt_calc_enabled = RImplementation.o.mt_calculate;
    o.mt_draw_enabled = RImplementation.o.mt_render;
    drawn_at = Device.dwTimeContinual;
    lay = !inside;
    if (lay)
    {
        // Laid over whole texels of the world, a square moved on samples the same spots: no edge of a roof crawls.
        square.middle.set(std::round(eye.x / texel) * texel, eye.y, std::round(eye.z / texel) * texel);
        square.half = half;
        square.laid = true;
        trees.clear();
    }

    // pre-allocate context
    context_id = RImplementation.alloc_context();
    VERIFY(context_id != R_dsgraph_structure::INVALID_CONTEXT_ID);
}

void render_rain::calculate()
{
    RainLight.direction.set(0.0f, -1.0f, 0.0f);
    RainLight.X.D[0].combine = rain_view(square.middle, square.half);
    RainLight.X.D[0].minX = RainLight.X.D[0].minY = 0;
    RainLight.X.D[0].maxX = RainLight.X.D[0].maxY = RImplementation.o.rain_smapsize;

    auto& dsgraph = RImplementation.get_context(context_id);
    dsgraph.o.phase = CRender::PHASE_SMAP;
    dsgraph.r_pmask(true, false);
    dsgraph.o.sector_id = RImplementation.get_largest_sector();
    dsgraph.o.xform = RainLight.X.D[0].combine;
    dsgraph.o.view_frustum.CreateFromMatrix(RainLight.X.D[0].combine, FRUSTUM_P_LRTB);
    dsgraph.o.view_pos.set(square.middle.x, square.middle.y + g_sky_map_rain->above, square.middle.z);
    dsgraph.o.mt_calculate = o.mt_calc_enabled;
    dsgraph.o.rain_map = true;
    // The fill walks the level and notes its trees; the frames between take those and what moves.
    dsgraph.o.smap_cache = lay ? 1 : 2;
    dsgraph.o.smap_trees = &trees;
    dsgraph.build_subspace();
    dsgraph.o.smap_trees = nullptr;
}

void render_rain::render()
{
    if (!o.active)
        return;

    auto& dsgraph = RImplementation.get_context(context_id);
    auto& cmd = dsgraph.cmd_list;
    CRenderTarget& T = *frame_target();
    GPU_MARK_CTX(cmd, RAIN);
    da_voxel_cut_rain(cmd, RainLight.X.D[0].combine);

    if (lay)
    {
        T.phase_smap_ortho(cmd, T.rt_smap_rain_static, RainLight.X.D[0].combine);
        cmd.ClearZB(T.rt_smap_rain_static, 1.0f);
        dsgraph.o.smap_draw = 1;
        dsgraph.render_graph(0);
    }
    // What stops a drop: the plants let it through.
    HW.get_context(cmd.context_id)->CopyResource(T.rt_smap_rain_cover->pSurface, T.rt_smap_rain_static->pSurface);
    T.phase_smap_ortho(cmd, T.rt_smap_rain_cover, RainLight.X.D[0].combine);
    dsgraph.o.smap_draw = 2;
    dsgraph.render_graph(0);
    da_voxel_render_rain(cmd);
    dsgraph.o.smap_draw = 0;
    if (!wet)
        return;
    // What keeps the ground dry: the trees too, and the crowns (flush).
    HW.get_context(cmd.context_id)->CopyResource(T.rt_smap_rain->pSurface, T.rt_smap_rain_cover->pSurface);
    T.phase_smap_ortho(cmd, T.rt_smap_rain, RainLight.X.D[0].combine);
    dsgraph.render_graph(0);
}

void render_rain::flush()
{
    if (o.active)
    {
        auto& dsgraph = RImplementation.get_context(context_id);

        dsgraph.cmd_list.submit();

        // ExecuteCommandList(..., FALSE) clears the immediate context; drop the immediate
        // backend's state cache so subsequent state sets are re-applied for real.
        RCache.Invalidate();
        RImplementation.release_context(context_id);

        // The plants shelter the ground under them as the stock ones did: their crowns from
        // above into the map just drawn (their frame is built in Calculate).
        if (wet && da_veg_casts_rain())
        {
            auto& cmd = RImplementation.get_imm_context().cmd_list;
            frame_target()->phase_smap_ortho(cmd, frame_target()->rt_smap_rain, RainLight.X.D[0].combine);
            da_veg_render_rain(cmd);
        }
    }

    if (!wet || !square.laid)
        return;

    auto& cmd_list_imm = RImplementation.get_imm_context().cmd_list;

    cmd_list_imm.Invalidate();

    // Restore XForms
    cmd_list_imm.set_xform_world(Fidentity);
    cmd_list_imm.set_xform_view(Device.mView);
    cmd_list_imm.set_xform_project(da_jitter_project(Device.mProject));

    // Accumulate
    GPU_MARK_CTX(cmd_list_imm, RainApply);

    cmd_list_imm.set_pass_targets(
        frame_target()->rt_Color,
        nullptr,
        nullptr,
        frame_target()->rt_Render_Depth
    );
    frame_target()->draw_rain(cmd_list_imm, RainLight);
    RainLight.frame_render = Device.dwFrame;
}
} // namespace xray::render
