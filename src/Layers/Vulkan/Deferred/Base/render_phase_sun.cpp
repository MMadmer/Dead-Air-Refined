#include "stdafx.h"

#include "xrCore/Tuning.h"
#include "xrCore/Threading/ParallelFor.hpp"
#include "r2_R_sun_support.h"
#include "Layers/Vulkan/Render/da_grass_blades.h"
#include "Layers/Vulkan/Render/da_veg.h"
#include "Layers/Vulkan/Render/da_voxel.h"
#include "Layers/Vulkan/Render/da_snow.h"
#include "Layers/Vulkan/Render/da_clusters.h"
#include "Layers/Vulkan/Deferred/da_rt.h"
#include "Layers/Vulkan/Backend/GpuTimers.h"

namespace xray::render
{
namespace
{
// configs\engine\sun_shadows.ltx
struct SunShadows
{
    float away, nearest, bias, grid, grid_held;

    void Read(const Tuning::Section& in)
    {
        in(away, "away");
        in(nearest, "nearest");
        in(bias, "bias");
        in(grid, "grid", 1.f);
        in(grid_held, "grid_held");
    }
};
const Tuning::Table<SunShadows> g_sun_shadows{"engine_sun_shadows"};

struct SunShadowsKept
{
    float turn, moves, sun_turn;

    void Read(const Tuning::Section& in)
    {
        in(turn, "turn", 0.f, 1.f);
        in(moves, "moves", 1.f);
        in(sun_turn, "sun_turn");
    }
};
const Tuning::Table<SunShadowsKept> g_sun_shadows_kept{"engine_sun_shadows_kept"};
} // namespace

// The boxes are the preset's, read every frame so that a change of the console shows at once.
float da_sun_cascade_size(u32 cascade)
{
    switch (cascade)
    {
    case 0: return ps_r__sun_cascade_near;
    case 1: return ps_r__sun_cascade_mid;
    default: return std::max(ps_r__sun_cascade_far, ps_r__sun_cascade_mid);
    }
}

void render_sun::init()
{
    m_sun_cascades[0].reset_chain = true;
    for (u32 i = 0; i < R__NUM_SUN_CASCADES; ++i)
    {
        m_sun_cascades[i].size = da_sun_cascade_size(i);
        m_sun_cascades[i].bias = m_sun_cascades[i].size * -g_sun_shadows->bias;
    }

    sun = (light*)RImplementation.Lights.sun._get();

    const Fcolor sun_color = sun->color;
    o.active = ps_r2_ls_flags.test(R2FLAG_SUN) && (u_diffuse2s(sun_color.r, sun_color.g, sun_color.b) > EPS);
    if (RImplementation.o.sunstatic)
        o.active = false;

    if (!o.active)
        return;

    decide_maps();

    // pre-allocate contexts
    for (u32 i = 0; i < R__NUM_SUN_CASCADES; ++i)
    {
        contexts_ids[i] = RImplementation.alloc_context();
        VERIFY(contexts_ids[i] != R_dsgraph_structure::INVALID_CONTEXT_ID);
    }

    o.mt_calc_enabled = RImplementation.o.mt_calculate;
    o.mt_draw_enabled = RImplementation.o.mt_render;
}
void render_sun::forget()
{
    for (smap_cache& kept : m_smap_cache)
        kept.valid = false;
}

// The middle and far cascades cover what lies past the near one, where a shadow that is a frame old cannot be told
// from a fresh one: their maps are drawn again every r__sun_cache_ms milliseconds, in turn, and a frame between two
// draws samples the kept map with the matrix it was drawn with. A kept map holds the casters of the view turned
// g_sky_map_sun->turn every way (calculate(), the plants, the blades), so it ends with a turn of the camera near that,
// with the camera's move (a share of the cascade's box), the sun's turn (by the chord, stable for near-parallel
// directions where acos loses precision) and the targets it was drawn into (forget()). Real time, not frames: at a frame time
// over the interval every map is drawn every frame, so a slow machine's shadows sway at its frame rate. The near
// cascade is drawn every frame: the actor and everything around him live there. Requires rt-array shadow maps, so
// the local lights (slice 0) cannot clobber the kept slices.
bool render_sun::cascade_cache_expired(u32 cascade_ind) const
{
    const smap_cache& c = m_smap_cache[cascade_ind];
    if (!c.valid)
        return true;

    if (Device.dwTimeContinual - c.time_ms >= u32(ps_r__sun_cache_ms))
        return true;

    // (A part of the turn its casters were taken for: a caster's bound and the camera's move take the rest.)
    if (c.cam_dir.dotproduct(Device.vCameraDirection) < cosf(g_sun_shadows_kept->turn * g_sky_map_sun->turn))
        return true;

    // ~5 m for the far cascade, where a static-shadow shift of that magnitude is not readable in the frame.
    const float move_limit = da_sun_cascade_size(cascade_ind) / g_sun_shadows_kept->moves;
    if (Device.vCameraPosition.distance_to(c.cam_pos) > move_limit)
        return true;

    const float chord = sun->direction.distance_to(c.sun_dir);
    if (rad2deg(2.f * asinf(chord > 2.f ? 1.f : chord * 0.5f)) > g_sun_shadows_kept->sun_turn)
        return true;

    return false;
}

// The frame's maps, decided before anything picks what a cascade draws (da_sun_cascade_renders). Two kept maps
// drawn in one frame would be drawn in one frame every time: the later one's age starts half an interval back, and
// they take turns from then on.
void render_sun::decide_maps()
{
    m_smap_render[0] = true;
    m_smap_stagger = false;
    const bool kept = da_sun_maps_kept();
    u32 drawn = 0;
    for (u32 i = 1; i < R__NUM_SUN_CASCADES; ++i)
    {
        m_smap_render[i] = !kept || cascade_cache_expired(i);
        drawn += m_smap_render[i];
    }
    m_smap_stagger = kept && drawn > 1;
}

bool da_sun_maps_kept() { return ps_r__sun_cache_ms > 0; }

bool da_sun_cascade_renders(u32 cascade)
{
    const render_sun& s = RImplementation.r_sun;
    return s.o.active && cascade < R__NUM_SUN_CASCADES && s.m_smap_render[cascade];
}

void render_sun::place()
{
    if (!o.active)
        return;

    // Lets begin from base frustum
    Fmatrix fullxform_inv = Device.mInvFullTransform;

    // Create approximate ortho-xform
    // view: auto find 'up' and 'right' vectors
    Fmatrix mdir_View, mdir_Project;
    Fvector L_dir, L_up, L_right, L_pos;
    L_pos.set(sun->position);
    L_dir.set(sun->direction).normalize();
    L_right.set(1, 0, 0);
    if (_abs(L_right.dotproduct(L_dir)) > .99f)
        L_right.set(0, 0, 1);
    L_up.crossproduct(L_dir, L_right).normalize();
    L_right.crossproduct(L_up, L_dir).normalize();
    mdir_View.build_camera_dir(L_pos, L_dir, L_up);

    // THIS NEED TO BE A CONSTATNT
    Fplane light_top_plane;
    light_top_plane.build_unit_normal(L_pos, L_dir);
    float dist = light_top_plane.classify(Device.vCameraPosition);

    // build viewport xform
    float view_dim = float(RImplementation.o.smapsize);
    Fmatrix m_viewport =
    {
        {view_dim / 2.f, 0.0f, 0.0f}, 0.0f,
        {0.0f, -view_dim / 2.f, 0.0f}, 0.0f,
        {0.0f, 0.0f, 1.0f}, 0.0f,
        {view_dim / 2.f, view_dim / 2.f, 0.0f}, 1.0f
    };
    Fmatrix m_viewport_inv;
    StoreFloat4x4((Float4x4*)&m_viewport_inv,
        Inverse(nullptr, LoadFloat4x4((Float4x4*)&m_viewport)));

    // Compute volume(s) - something like a frustum for infinite directional light
    // Also compute virtual light position and sector it is inside
    xr_vector<Fplane> cull_planes;

    for (u32 cascade_ind = 0; cascade_ind < R__NUM_SUN_CASCADES; ++cascade_ind)
    {
        cull_planes.clear();

        //******************************* Need to be placed after cuboid built **************************
        m_views[cascade_ind].from.mad(Device.vCameraPosition, sun->direction, -g_sun_shadows->away);

        using t_cuboid = FixedConvexVolume<false>;

        t_cuboid light_cuboid;
        {
            // Initialize the first cascade rays, then each cascade will initialize rays for next one.
            if (cascade_ind == 0 || m_sun_cascades[cascade_ind].reset_chain)
            {
                Fvector3 near_p, edge_vec;
                light_cuboid.view_frustum_rays.reserve(4);
                for (int p = 0; p < 4; p++)
                {
                    near_p = wform(fullxform_inv, sun::corners[sun::facetable[4][p]]);

                    edge_vec = wform(fullxform_inv, sun::corners[sun::facetable[5][p]]);
                    edge_vec.sub(near_p);
                    edge_vec.normalize();

                    light_cuboid.view_frustum_rays.emplace_back(near_p, edge_vec);
                }
            }
            else
                light_cuboid.view_frustum_rays = m_sun_cascades[cascade_ind].rays;

            light_cuboid.view_ray.P = Device.vCameraPosition;
            light_cuboid.view_ray.D = Device.vCameraDirection;
            light_cuboid.light_ray.P = L_pos;
            light_cuboid.light_ray.D = L_dir;
        }

        float map_size = m_sun_cascades[cascade_ind].size;
        StoreFloat4x4((Float4x4*)&mdir_Project, OrthographicOffCenterLH(
            -map_size * 0.5f, map_size * 0.5f, -map_size * 0.5f,
            map_size * 0.5f, g_sun_shadows->nearest, dist + /*sqrt(2)*/ 1.41421f * map_size)
        );
        //////////////////////////////////////////////////////////////////////////
        // snap view-position to pixel
        m_views[cascade_ind].xform.mul(mdir_Project, mdir_View);
        Fmatrix cull_xform_inv;
        cull_xform_inv.invert(m_views[cascade_ind].xform);

        for (int p = 0; p < 8; p++)
        {
            Fvector3 xf = wform(cull_xform_inv, sun::corners[p]);
            light_cuboid.light_cuboid_points[p] = xf;
        }

        // only side planes
        for (int plane = 0; plane < 4; plane++)
        {
            for (int pt = 0; pt < 4; pt++)
            {
                int asd = sun::facetable[plane][pt];
                light_cuboid.light_cuboid_polys[plane].points[pt] = asd;
            }
        }

        Fvector lightXZshift;
        // (A kept map's casters are the turned view's: cascade_cache_expired.)
        light_cuboid.compute_caster_model_fixed(
            cull_planes, lightXZshift,
            m_sun_cascades[cascade_ind].size,
            m_sun_cascades[cascade_ind].reset_chain,
            cascade_ind > 0 && da_sun_maps_kept() ? g_sky_map_sun->turn : 0.f
        );

        // Initialize rays for the next cascade
        if (cascade_ind < R__NUM_SUN_CASCADES - 1)
            m_sun_cascades[cascade_ind + 1].rays = light_cuboid.view_frustum_rays;

        Fvector cam_shifted = L_pos;
        cam_shifted.add(lightXZshift);

        // rebuild the view transform with the shift.
        mdir_View.identity();
        mdir_View.build_camera_dir(cam_shifted, L_dir, L_up);
        m_views[cascade_ind].xform.identity();
        m_views[cascade_ind].xform.mul(mdir_Project, mdir_View);
        cull_xform_inv.invert(m_views[cascade_ind].xform);

        // The texel grid is aligned in steps of so many texels.
        const float align_granularity = g_sun_shadows->grid;

        // Create frustum for query
        m_views[cascade_ind].frustum._clear();
        for (auto& cull_plane : cull_planes)
            m_views[cascade_ind].frustum._add(cull_plane);

        {
            Fvector cam_pixel = wform(m_viewport, wform(m_views[cascade_ind].xform, m_snap_anchor[cascade_ind]));
            Fvector shift_proj = lightXZshift;
            m_views[cascade_ind].xform.transform_dir(shift_proj);
            m_viewport.transform_dir(shift_proj);

            // Dead zone around zero: the stock sign-only snap flips between a step forward and a step back
            // whenever the cuboid shift hovers near zero (the sun barely moves per frame), and
            // with the cascade rebuilt every frame the whole shadow map oscillated by a step
            // at frame rate - visible as sun shadows shimmering while standing still. A shift
            // smaller than the alignment step carries no information; snap it to zero instead.
            shift_proj.x = _abs(shift_proj.x) < align_granularity
                ? 0.f
                : (shift_proj.x > 0 ? align_granularity : -align_granularity);
            shift_proj.y = _abs(shift_proj.y) < align_granularity
                ? 0.f
                : (shift_proj.y > 0 ? align_granularity : -align_granularity);
            shift_proj.z = 0;

            cam_pixel.x = cam_pixel.x / align_granularity - floorf(cam_pixel.x / align_granularity);
            cam_pixel.y = cam_pixel.y / align_granularity - floorf(cam_pixel.y / align_granularity);
            cam_pixel.x *= align_granularity;
            cam_pixel.y *= align_granularity;
            cam_pixel.z = 0;

            cam_pixel.sub(shift_proj);

            m_viewport_inv.transform_dir(cam_pixel);
            cull_xform_inv.transform_dir(cam_pixel);
            Fvector diff = cam_pixel;
            static float sign_test = -1.f;
            diff.mul(sign_test);
            Fmatrix adjust;
            adjust.translate(diff);
            m_views[cascade_ind].xform.mulB_44(adjust);
        }

        // Snap hysteresis. The volume is refit every frame, and actor idle sway keeps the
        // aligned matrix hovering at a grid node boundary, flipping between the two
        // neighbouring nodes at frame rate - visible as sun shadows shimmering in place at
        // high fps. Keep the previous frame's matrix bit-exact while the refit stays within
        // one node of it; a real sun or camera move walks farther and applies immediately.
        {
            const Fmatrix& previous = m_sun_cascades[cascade_ind].xform;
            const float* fresh = m_views[cascade_ind].xform[0];
            const float* held = previous[0];
            float drift = 0.f;
            for (int e = 0; e < 16; ++e)
                drift = _max(drift, _abs(fresh[e] - held[e]));
            const float neighbour_node = g_sun_shadows->grid_held * 2.f / float(RImplementation.o.smapsize);
            if (_valid(drift) && drift < neighbour_node)
                m_views[cascade_ind].xform = previous;
        }

        // The cache decision lands here, before the matrix goes anywhere else: reusing the
        // map means reusing the exact matrix it was rendered with, otherwise lighting picks
        // shadows from a map taken under a different view and they swim across the screen.
        if (m_smap_render[cascade_ind])
        {
            if (cascade_ind > 0)
            {
                smap_cache& c = m_smap_cache[cascade_ind];
                c.xform = m_views[cascade_ind].xform;
                c.cam_pos = Device.vCameraPosition;
                c.cam_dir = Device.vCameraDirection;
                c.sun_dir = sun->direction;
                // (The last of two maps drawn together takes its turn half an interval early: decide_maps.)
                const bool early = m_smap_stagger && cascade_ind + 1 == R__NUM_SUN_CASCADES;
                c.time_ms = Device.dwTimeContinual - (early ? u32(ps_r__sun_cache_ms) / 2 : 0u);
                c.valid = true;
            }
        }
        else
            m_views[cascade_ind].xform = m_smap_cache[cascade_ind].xform;

        m_sun_cascades[cascade_ind].xform = m_views[cascade_ind].xform;

        // The grid's anchor follows the camera by whole steps of the grid, so it stays near it (the grid turns with the
        // sun about the anchor) and never changes its phase: an anchor taken anew every four metres of the way drew
        // every shadow's edge again a fraction of a texel aside, all of them in one frame.
        {
            Fvector& anchor = m_snap_anchor[cascade_ind];
            Fvector step = wform(m_viewport, wform(m_views[cascade_ind].xform, Device.vCameraPosition));
            step.sub(wform(m_viewport, wform(m_views[cascade_ind].xform, anchor)));
            step.x = roundf(step.x / align_granularity) * align_granularity;
            step.y = roundf(step.y / align_granularity) * align_granularity;
            Fmatrix to_world;
            to_world.invert(m_views[cascade_ind].xform);
            m_viewport_inv.transform_dir(step);
            to_world.transform_dir(step);
            if (_valid(step))
                anchor.add(step);
        }

        s32 limit = RImplementation.o.smapsize - 1;
        sun->X.D[cascade_ind].minX = 0;
        sun->X.D[cascade_ind].maxX = limit;
        sun->X.D[cascade_ind].minY = 0;
        sun->X.D[cascade_ind].maxY = limit;
        sun->X.D[cascade_ind].combine = m_views[cascade_ind].xform;
    }
}

bool render_sun::reaches(u32 cascade_ind, const Fvector& at, float radius) const
{
    const sun::cascade& map = m_sun_cascades[cascade_ind];
    const Fvector p = wform(map.xform, at);
    return std::max(_abs(p.x), _abs(p.y)) <= 1.f + 2.f * radius / map.size;
}

void render_sun::calculate()
{
    const auto process_cascade = [this](const TaskRange<u32>& range)
    {
        for (u32 cascade_ind = range.begin(); cascade_ind != range.end(); ++cascade_ind)
        {
            // Cached cascade: culling the scene into the context would be wasted — render()
            // skips the draw entirely and the atlas slice keeps its contents.
            if (!m_smap_render[cascade_ind])
                continue;

            // Begin SMAP-render
            auto& dsgraph = RImplementation.get_context(contexts_ids[cascade_ind]);
            {
                dsgraph.o.phase = CRender::PHASE_SMAP;
                dsgraph.r_pmask(true, RImplementation.o.Tshadows);
                dsgraph.o.sector_id = RImplementation.get_largest_sector();
                dsgraph.o.xform = m_views[cascade_ind].xform;
                dsgraph.o.view_frustum = m_views[cascade_ind].frustum;
                dsgraph.o.view_pos = m_views[cascade_ind].from;
                // Ray traced sun shadows cover the static casters of the near and middle maps.
                dsgraph.o.rt_skip_static = cascade_ind < 2 && da_rt_skip_static_casters();
                dsgraph.o.rt_skip_moving = dsgraph.o.rt_skip_static;

                // Fill the database
                dsgraph.build_subspace();
            }
        }
    };

    const u32 grain = o.mt_calc_enabled ? 1 : R__NUM_SUN_CASCADES;
    xr_parallel_for("sun: choose", TaskRange<u32>(0, R__NUM_SUN_CASCADES, grain), process_cascade);
}

void render_sun::render()
{
    if (!o.active)
        return;

    // Render shadow-map
    const auto render_cascade = [&, this](const TaskRange<u32>& range)
    {
        for (u32 cascade_ind = range.begin(); cascade_ind != range.end(); ++cascade_ind)
        {

            // Same skip as in calculate(): the slice already holds the cached map, and
            // phase_smap_direct would clear it first thing.
            if (!m_smap_render[cascade_ind])
                continue;

            auto& dsgraph = RImplementation.get_context(contexts_ids[cascade_ind]);

            bool bNormal = !dsgraph.mapNormalPasses[0][0].empty() || !dsgraph.mapMatrixPasses[0][0].empty();
            bool bSpecial = !dsgraph.mapNormalPasses[1][0].empty() || !dsgraph.mapMatrixPasses[1][0].empty() ||
                !dsgraph.mapSorted.empty();
            // Never into the far map: a blade there is a third of a metre of texel that the wind
            // switches on and off, and the ground under it flickered. The middle box is sized to
            // reach as far as grass casts (configs\engine\quality_presets.ltx).
            const bool renderDetails = ps_r_sun_details >= detail_shadow_medium &&
                (cascade_ind == 0 || ps_r_sun_details >= detail_shadow_high) &&
                cascade_ind + 1 < R__NUM_SUN_CASCADES && RImplementation.Details &&
                RImplementation.Details->HasRenderableDetails();
            // The blades cast into the near map always and into the middle one from Default up, never
            // into the far one; r2_sun_details keeps governing the stock cards only.
            const bool grassBlades = da_grass_casts(cascade_ind);
            const bool shrubs = da_veg_casts(cascade_ind);
            const bool snow = da_snow_casts(cascade_ind);
            const bool terrain = da_voxel_casts(cascade_ind);
            if (bNormal || bSpecial || renderDetails || grassBlades || shrubs || snow || terrain)
            {
                // The cascade's clusters culled on its context before its map is set (da_clusters.h).
                da_clusters_cull(dsgraph, da_clusters_shadow_view(Fidentity, sun->X.D[cascade_ind].combine,
                    float(RImplementation.o.smapsize), 2));
                // The plants outside the cascade's box leave its draws (da_veg.h).
                if (shrubs)
                    da_veg_cut_cascade(dsgraph.cmd_list, cascade_ind, sun->X.D[cascade_ind].combine);
                if (terrain)
                    da_voxel_cut_cascade(dsgraph.cmd_list, cascade_ind, sun->X.D[cascade_ind].combine);
                frame_target()->phase_smap_direct(dsgraph.cmd_list, sun, cascade_ind);
                dsgraph.cmd_list.StateManager.OverrideDepthBias(true, ps_r__smap_depth_bias, ps_r__smap_slope_bias);
                dsgraph.cmd_list.set_xform_world(Fidentity);
                dsgraph.cmd_list.set_xform_view(Fidentity);
                dsgraph.cmd_list.set_xform_project(sun->X.D[cascade_ind].combine);
                dsgraph.render_graph(0);
                if (terrain)
                    da_voxel_render_cascade(dsgraph.cmd_list, cascade_ind);
                if (renderDetails)
                    RImplementation.Details->Render(dsgraph.cmd_list, false, &dsgraph.o.view_frustum);
                if (grassBlades)
                    da_grass_render_cascade(dsgraph.cmd_list, cascade_ind);
                if (shrubs)
                    da_veg_render_cascade(dsgraph.cmd_list, cascade_ind);
                if (snow)
                    da_snow_render_cascade(dsgraph.cmd_list, cascade_ind, sun->X.D[cascade_ind].combine);
                sun->X.D[cascade_ind].transluent = FALSE;
                if (bSpecial)
                {
                    VERIFY(RImplementation.o.Tshadows);
                    sun->X.D[cascade_ind].transluent = TRUE;
                    frame_target()->phase_smap_direct_tsh(dsgraph.cmd_list, sun, cascade_ind);
                    dsgraph.render_graph(1); // normal level, secondary priority
                    dsgraph.render_sorted(); // strict-sorted geoms
                }
                dsgraph.cmd_list.StateManager.OverrideDepthBias(false);
            }
            else
            {
                // The accumulate pass samples this slice regardless, and local lights wrote
                // their atlas into slice 0 last frame. An empty caster graph must therefore
                // still clear its slice to "no shadow", or the whole sun contribution drowns
                // in garbage shadows on view angles where the portal walk finds no casters.
                frame_target()->phase_smap_direct(dsgraph.cmd_list, sun, cascade_ind);
            }

        }
    };

    const u32 grain = o.mt_draw_enabled ? 1 : R__NUM_SUN_CASCADES;
    xr_parallel_for("sun: draw", TaskRange<u32>(0, R__NUM_SUN_CASCADES, grain), render_cascade);
}

void render_sun::flush()
{
    if (!o.active)
        return;

    for (u32 cascade_ind = 0; cascade_ind < R__NUM_SUN_CASCADES; ++cascade_ind)
    {
        // A frame that logs its anatomy (r__gpu_log) executes the cascade's map apart from its accumulation, the
        // only way to time the two: a timestamp goes on the immediate context, the list records both. The list's
        // end resets its context's state, and its backend cache with it.
        if (GpuTimers.detailed())
        {
            CBackend& map = RImplementation.get_context(contexts_ids[cascade_ind]).cmd_list;
            {
                CGpuTimerScope gpu_map(CGpuTimers::Slot(CGpuTimers::SunMap0 + cascade_ind));
                map.submit();
            }
            map.Invalidate();
            // The exact early-out's depth ranges apart from the accumulation, to be timed.
            if (frame_target()->gvk_sun_ranges_due(cascade_ind, m_smap_render[cascade_ind]))
            {
                {
                    CGpuTimerScope gpu_mm(CGpuTimers::SunMinMax);
                    frame_target()->gvk_sun_minmax(map, cascade_ind);
                    map.submit();
                }
                map.Invalidate();
                m_gvk_mm_done[cascade_ind] = true;
            }
        }
        CGpuTimerScope gpu_accum(CGpuTimers::Slot(CGpuTimers::SunAccum0 + cascade_ind));
        accumulate_cascade(cascade_ind);
    }

    auto &cmd_list_imm = RImplementation.get_imm_context().cmd_list;
    cmd_list_imm.Invalidate();

    // Restore XForms
    cmd_list_imm.set_xform_world(Fidentity);
    cmd_list_imm.set_xform_view(Device.mView);
    cmd_list_imm.set_xform_project(da_jitter_project(Device.mProject));
}

void render_sun::accumulate_cascade(u32 cascade_ind)
{

    auto* target  = frame_target();
    auto& dsgraph = RImplementation.get_context(contexts_ids[cascade_ind]);

    if (!m_gvk_mm_done[cascade_ind] && target->gvk_sun_ranges_due(cascade_ind, m_smap_render[cascade_ind]))
        target->gvk_sun_minmax(dsgraph.cmd_list, cascade_ind);
    m_gvk_mm_done[cascade_ind] = false;

    // Accumulate
    target->rt_smap_depth->set_slice_read(cascade_ind);
    if (cascade_ind == 0)
    {
        GPU_MARK_CTX(dsgraph.cmd_list, SE_SUN_NEAR);
        target->accum_direct_cascade(dsgraph.cmd_list, SE_SUN_NEAR, m_sun_cascades[cascade_ind].xform,
                                                     m_sun_cascades[cascade_ind].xform, m_sun_cascades[cascade_ind].bias);
    }
    else if (cascade_ind < R__NUM_SUN_CASCADES - 1)
    {
        GPU_MARK_CTX(dsgraph.cmd_list, SE_SUN_MIDDLE);
        target->accum_direct_cascade(dsgraph.cmd_list, SE_SUN_MIDDLE, m_sun_cascades[cascade_ind].xform,
                                                     m_sun_cascades[cascade_ind - 1].xform, m_sun_cascades[cascade_ind].bias);
    }
    else
    {
        GPU_MARK_CTX(dsgraph.cmd_list, SE_SUN_FAR);
        target->accum_direct_cascade(dsgraph.cmd_list, SE_SUN_FAR, m_sun_cascades[cascade_ind].xform,
                                                     m_sun_cascades[cascade_ind - 1].xform, m_sun_cascades[cascade_ind].bias);
    }

    dsgraph.cmd_list.submit(); // TODO: move into release (rename to submit?)

    // ExecuteCommandList(..., FALSE) inside submit() clears the immediate context to the
    // default state, so the immediate backend's state cache must not survive it: otherwise
    // the next "set the same render target" is skipped as redundant and every deferred
    // light volume after this point rasterizes into a NULL target - local light vanishes
    // wholesale at view angles where the submit lands between the sun and the lamps.
    RCache.Invalidate();
    RImplementation.release_context(dsgraph.context_id);
}
} // namespace xray::render
