#include "stdafx.h"

#include "FHierrarhyVisual.h"
#include "FSkinned.h"
#include "SkeletonCustom.h"
#include "xrCore/Threading/ParallelFor.hpp"
#include "xrEngine/CustomHUD.h"
#include "xrEngine/IRenderable.h"
#include "xrEngine/xr_object.h"

#include "FLOD.h"
#include "LightTrack.h"
#include "StaticScene.h"
#include "da_texture_stream.h"
#include "ParticleGroup.h"
#include "FTreeVisual.h"
#include "Layers/Vulkan/Deferred/da_rt.h"
#include "Layers/Vulkan/Deferred/da_gpu_trees.h"

// The left-handed hud's sign (xr_ioc_cmd.cpp), declared outside the render namespace like every engine variable.
extern float g_hud_mirror;

namespace xray::render
{
using namespace R_dsgraph;

////////////////////////////////////////////////////////////////////////////////////////////////////
// Scene graph actual insertion and sorting ////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////////////////////////
float r_ssaDISCARD;
// Vegetation billboards (FLOD) get their own, lower discard threshold: they fill the far
// background and cost four vertices each, unlike everything else the shared threshold drags.
float r_ssaVEG_DISCARD;
float r_ssaDONTSORT;
float r_ssaLOD_A, r_ssaLOD_B;
float r_ssaGLOD_start, r_ssaGLOD_end;
float r_ssaHZBvsTEX;

// The main view draws a visual crossing its draw distance with a dithered share of its pixels that ramps over
// r__fade_time (da_fade.h, TAA resolves it), instead of a pop: the level's own by StaticScene, whatever moves by
// fade_gate.
bool R_dsgraph_structure::fade_view() const
{
    return o.is_main_pass && o.phase == CRender::PHASE_NORMAL && ps_r__fade_time > 0.f;
}

float R_dsgraph_structure::fade_gate(dxRender_Visual* visual, bool in_range)
{
    vis_data& vis = visual->vis;
    const float now = Device.fTimeGlobal;
    const float span = ps_r__fade_time;
    const auto share = [&] {
        const float t = clampr((now - vis.fade_since) / span, 0.f, 1.f);
        return vis.fade_in ? t : 1.f - t;
    };
    // Judged without a gap, a flip starts a fade from where the last one stands. After a gap - out of the frustum,
    // behind an occluder, first sight - the verdict holds at once: the visual entered the view, it did not cross
    // its distance in it.
    if (Device.dwFrame - vis.fade_frame <= 2)
    {
        if (in_range != vis.fade_in)
        {
            const float was = share();
            vis.fade_in = in_range;
            vis.fade_since = now - (in_range ? was : 1.f - was) * span;
        }
    }
    else
    {
        vis.fade_in = in_range;
        vis.fade_since = now - span;
    }
    vis.fade_frame = Device.dwFrame;
    const float cover = share();
    if (cover > 0.f)
        ++fade_counts[cover < 1.f];
    return cover;
}

ICF float CalcSSA(float& distSQ, Fvector& C, dxRender_Visual* V)
{
    float R = V->vis.sphere.R + 0;
    distSQ = Device.vCameraPosition.distance_to_sqr(C) + EPS;
    return R / distSQ;
}
ICF float CalcSSA(float& distSQ, Fvector& C, float R)
{
    distSQ = Device.vCameraPosition.distance_to_sqr(C) + EPS;
    return R / distSQ;
}

void R_dsgraph_structure::insert_dynamic(const ScenePart& part, IRenderable* root, dxRender_Visual* pVisual, Fvector& Center)
{
    const Fmatrix& xform = part.xform;

    // Ghosts stay in shadow-map passes but never enter regular or distortion graphs.
    if ((part.flags & ScenePart::Ghost) && o.phase != CRender::PHASE_SMAP)
        return;

    float distSQ;
    float SSA = CalcSSA(distSQ, Center, pVisual);
    if (fade_view() && !(part.flags & ScenePart::Hands))
    {
        // One kept last time stays until it is smaller by the dead band of the level's own (LeafGroup.h).
        const float limit = pVisual->vis.fade_in ? r_ssaDISCARD / _sqr(LeafGroup::Sticky) : r_ssaDISCARD;
        const float cover = fade_gate(pVisual, SSA > limit);
        if (cover <= 0.f)
            return;
        pVisual->vis.fade_draw = ps_r__fade_qa > 0.f ? ps_r__fade_qa : _min(cover, pVisual->vis.share);
    }
    else if (SSA <= r_ssaDISCARD)
        return;
    if (CSkeletonX* skin = skeleton_part(pVisual))
        skin->listed();

    // The hands go to the lists of their own, which only the main view draws: in a light's view they are casters like any
    // other. The main view has its z-prefill on PHASE_SMAP too.
    const bool hud = (part.flags & ScenePart::Hands) && !(o.phase == CRender::PHASE_SMAP && !o.is_main_pass);

    // Distortive geometry should be marked and the renderer special-cases it
    // a) Allow to optimize RT order
    // b) Should be rendered to special distort buffer in another pass
    VERIFY(pVisual->shader._get());
    const Shader* vis_sh = pVisual->shader._get();
    // Whole from its first frame. What is held in the hands does not wait: a pass that binds its texture loads it.
    if (vis_sh && !hud && !da_texture_stream_there(*vis_sh, pVisual->vis.sphere.R, distSQ, o.phase == CRender::PHASE_NORMAL))
        return;
    ShaderElement* sh_d = vis_sh ? vis_sh->E[4]._get() : nullptr; // 4=L_special
    if (sh_d)
    {
        if (RImplementation.o.distortion && sh_d && sh_d->flags.bDistort && o.pmask[sh_d->flags.iPriority / 2])
        {
            (hud ? mapHUDDistort : mapDistort)
                .insert_anyway(distSQ, _MatrixItemS({ SSA, root, pVisual, xform, sh_d })); // sh_d -> L_special
        }
    }

    // Select shader
    ShaderElement* sh = RImplementation.rimp_select_sh_dynamic(pVisual, distSQ, o.phase);
    if (!sh)
        return;
    if (!o.pmask[sh->flags.iPriority / 2])
        return;
    // The mips its textures need at this size on the screen (da_texture_stream.h); the first-person ones all of them.
    if (o.phase == CRender::PHASE_NORMAL)
        da_texture_stream_want(*sh, pVisual->vis.sphere.R, hud ? 0.f : distSQ);

    if (hud)
    {
        if (sh->flags.bStrictB2F)
        {
            mapHUDSorted.insert_anyway(distSQ, _MatrixItemS({ SSA, root, pVisual, xform, sh }));
            return;
        }
        mapHUD.insert_anyway(distSQ, _MatrixItemS({ SSA, root, pVisual, xform, sh }));

        if (sh->flags.bEmissive && sh_d)
            mapHUDEmissive.insert_anyway(distSQ, _MatrixItemS({ SSA, root, pVisual, xform, sh_d })); // sh_d -> L_special
        return;
    }

// Shadows registering

    // strict-sorting selection
    if (sh->flags.bStrictB2F)
    {
        mapSorted.insert_anyway(distSQ, _MatrixItemS({ SSA, root, pVisual, xform, sh }));
        return;
    }

    // Emissive geometry should be marked and the renderer special-cases it
    // a) Allow to skeep already lit pixels
    // b) Allow to make them 100% lit and really bright
    // c) Should not cast shadows
    // d) Should be rendered to accumulation buffer in the second pass
    if (sh->flags.bEmissive)
    {
        mapEmissive.insert_anyway(distSQ, _MatrixItemS({ SSA, root, pVisual, xform, sh_d })); // sh_d -> L_special
    }
    if (sh->flags.bWmark && o.pmask_wmark)
    {
        mapWmark.insert_anyway(distSQ, _MatrixItemS({ SSA, root, pVisual, xform, sh }));
        return;
    }

    for (u32 iPass = 0; iPass < sh->passes.size(); ++iPass)
    {
        SPass* pass = sh->passes[iPass]._get();
        mapMatrixItems& matrixItems = get_matrix_pass_items(sh->flags.iPriority / 2, iPass, pass);

        // Create common node
        matrixItems.emplace_back(_MatrixItem{ SSA, root, pVisual, xform });

        // Need to sort for HZB efficient use
        if (SSA > matrixItems.ssa)
        {
            matrixItems.ssa = SSA;
        }
    }
}

void R_dsgraph_structure::insert_static(dxRender_Visual* pVisual, float cover)
{
    if (o.rt_skip_static && pVisual->rt_static)
        return;

    CRender& RI = RImplementation;

    float distSQ;
    float SSA = CalcSSA(distSQ, pVisual->vis.sphere.P, pVisual);
    if (cover < 1.f)
    {
        pVisual->vis.fade_draw = cover;
        pVisual->vis.fade_frame = Device.dwFrame;
    }

    // Distortive geometry should be marked and the renderer special-cases it
    // a) Allow to optimize RT order
    // b) Should be rendered to special distort buffer in another pass
    VERIFY(pVisual->shader._get());
    const Shader* vis_sh = pVisual->shader._get();
    // A piece of the level that streams in: whole from its first frame.
    if (vis_sh && !da_texture_stream_there(*vis_sh, pVisual->vis.sphere.R, distSQ, o.phase == CRender::PHASE_NORMAL))
        return;
    ShaderElement* sh_d = vis_sh ? vis_sh->E[4]._get() : nullptr; // 4=L_special
    if (sh_d)
    {
        if (RImplementation.o.distortion && sh_d && sh_d->flags.bDistort && o.pmask[sh_d->flags.iPriority / 2])
        {
            mapDistort.insert_anyway(distSQ, _MatrixItemS({ SSA, nullptr, pVisual, Fidentity, sh_d })); // sh_d -> L_special
        }
    }

    // Select shader
    ShaderElement* sh = RImplementation.rimp_select_sh_static(pVisual, distSQ, o.phase);
    if (!sh)
        return;
    if (!o.pmask[sh->flags.iPriority / 2])
        return;
    // The mips its textures need at this size on the screen (da_texture_stream.h).
    if (o.phase == CRender::PHASE_NORMAL)
        da_texture_stream_want(*sh, pVisual->vis.sphere.R, distSQ);
    // The lamp shadow cache holds this face's opaque statics (da_smap_cache.h); the swaying trees are drawn live, and
    // the fill notes them for the frames that skip the walk.
    const bool tree = pVisual->Type == MT_TREE_ST || pVisual->Type == MT_TREE_PM;
    if (o.smap_cache == 2 && !tree && sh->flags.iPriority / 2 == 0 && !sh->flags.bStrictB2F)
        return;
    if (o.smap_cache == 1 && tree && o.smap_trees)
        o.smap_trees->push_back(pVisual);

    // strict-sorting selection
    if (sh->flags.bStrictB2F)
    {
        // TODO: Выяснить, почему в единственном месте параметр ssa не используется
        // Визуально различий не замечено
        mapSorted.insert_anyway(distSQ, _MatrixItemS({ /*0*/SSA, nullptr, pVisual, Fidentity, sh }));
        return;
    }

    // Emissive geometry should be marked and the renderer special-cases it
    // a) Allow to skeep already lit pixels
    // b) Allow to make them 100% lit and really bright
    // c) Should not cast shadows
    // d) Should be rendered to accumulation buffer in the second pass
    if (sh->flags.bEmissive && sh_d)
    {
        mapEmissive.insert_anyway(distSQ, _MatrixItemS({ SSA, nullptr, pVisual, Fidentity, sh_d })); // sh_d -> L_special
    }
    if (sh->flags.bWmark && o.pmask_wmark)
    {
        mapWmark.insert_anyway(distSQ, _MatrixItemS({ SSA, nullptr, pVisual, Fidentity, sh }));
        return;
    }

    if (val_feedback && counter_S == val_feedback_breakp)
        val_feedback->rfeedback_static(pVisual);

    counter_S++;

    for (u32 iPass = 0; iPass < sh->passes.size(); ++iPass)
    {
        SPass* pass = sh->passes[iPass]._get();
        mapNormalItems& normalItems = get_normal_pass_items(sh->flags.iPriority / 2, iPass, pass);

        normalItems.emplace_back(_NormalItem{ SSA, pVisual });

        // Need to sort for HZB efficient use
        if (SSA > normalItems.ssa)
        {
            normalItems.ssa = SSA;
        }
    }
}

////////////////////////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////////////////////////
void R_dsgraph_structure::add_part(const ScenePart& part, IRenderable* root)
{
    add_leafs_dynamic(part, root, static_cast<dxRender_Visual*>(part.visual));
}

void R_dsgraph_structure::add_viewer_parts(std::span<const ScenePart> parts)
{
    IGameObject* viewer = g_pWorld->CurrentViewEntity();
    for (const ScenePart& part : parts)
    {
        part.owner->renderable_Drawn();
        add_part(part, viewer->H_Root());
    }
}

void R_dsgraph_structure::add_leafs_dynamic(const ScenePart& part, IRenderable* root, dxRender_Visual* pVisual)
{
    if (!pVisual)
        return;

    // Visual is 100% visible - simply add it
    switch (pVisual->Type)
    {
    case MT_PARTICLE_GROUP:
    {
        // Add all children, doesn't perform any tests
        PS::CParticleGroup* pG = (PS::CParticleGroup*)pVisual;
        for (auto& it : pG->items)
        {
            PS::CParticleGroup::SItem& I = it;
            if (I._effect)
                add_leafs_dynamic(part, root, I._effect);
            for (auto& pit : I._children_related)
                add_leafs_dynamic(part, root, pit);
            for (auto& pit : I._children_free)
                add_leafs_dynamic(part, root, pit);
        }
    }
        return;
    case MT_HIERRARHY:
    {
        // Add all children, doesn't perform any tests
        FHierrarhyVisual* pV = (FHierrarhyVisual*)pVisual;
        for (auto& i : pV->children)
        {
                                                         // [use shader data from parent model, rather than it childrens]

            add_leafs_dynamic(part, root, i);
        }
    }
        return;
    case MT_SKELETON_ANIM:
    case MT_SKELETON_RIGID:
    {
        // Add all children, doesn't perform any tests
        CKinematics* pV = (CKinematics*)pVisual;
        BOOL _use_lod = FALSE;
        if (pV->m_lod)
        {
            Fvector Tpos;
            float D;
            part.xform.transform_tiny(Tpos, pV->vis.sphere.P);
            float ssa = CalcSSA(D, Tpos, pV->vis.sphere.R / 2.f); // assume dynamics never consume full sphere
            if (ssa < r_ssaLOD_A)
                _use_lod = TRUE;
        }
        if (_use_lod)
        {
            add_leafs_dynamic(part, root, pV->m_lod);
        }
        else
        {
            pV->CalculateBones(TRUE);
            if (o.phase == CRender::PHASE_NORMAL && !(part.flags & ScenePart::Hands))
                pV->shown_frame = Device.dwFrame;
            for (auto& i : pV->children)
            {
                                                             // [use shader data from parent model, rather than it childrens]
                add_leafs_dynamic(part, root, i);
            }
        }
    }
        return;
    default:
    {
        // General type of visual
        // Calculate distance to it's center
        Fvector Tpos;
        part.xform.transform_tiny(Tpos, pVisual->vis.sphere.P);
        insert_dynamic(part, root, pVisual, Tpos);
    }
        return;
    }
}

void R_dsgraph_structure::add_statics(const CSector& sector)
{
    const CHOM& hom = RImplementation.HOM;
    StaticScene::Sector& statics = RImplementation.Statics.sector(u32(sector.unique_id));
    static_openings.clear();
    for (const CFrustum& frustum : sector.r_frustums[context_id])
        static_openings.emplace_back(frustum);

    // A fill of a lamp's shadow cache keeps every caster: the slot outlives the camera's distance to them.
    const bool fill = o.smap_cache == 1;
    const bool fades = fade_view();
    const bool listing = gd_walk == u8(DaGpuTreeWalk::main);
    const auto add_leaf = [&](dxRender_Visual* visual, float cover) {
        if (cover > 0.f)
            insert_static(visual, fades && ps_r__fade_qa > 0.f ? ps_r__fade_qa : cover);
    };
    for (StaticScene::Group& group : statics.groups)
    {
        u64 wanted = fill ? group.held : fades ? group.drawn | group.fading : group.drawn;
        if (gd_walk == u8(DaGpuTreeWalk::skip))
            wanted &= ~group.registered;
        else if (listing) // the GPU draws a tree whole or not at all
            wanted &= group.drawn | ~group.registered;

        u64 seen = 0;
        for (const LeafOpening& opening : static_openings)
        {
            if (seen == wanted)
                break;
            seen |= group.seen_through(opening, wanted & ~seen);
        }
        if (!seen || (o.use_hom && !hom.visible(group.box(), group.next_test)))
            continue;
        if (fades)
        {
            fade_counts[0] += u32(std::popcount(seen & ~group.fading));
            fade_counts[1] += u32(std::popcount(seen & group.fading));
        }

        u8 order[StaticScene::Group::Size];
        u32 count = 0;
        for (u64 left = seen; left; left &= left - 1)
            order[count++] = u8(std::countr_zero(left));
        for (u32 k = 0; k < count; ++k)
        {
            // The visuals lie all over the memory: the ones to come are asked for while this one is judged.
            constexpr u32 ahead = 3;
            if (k + ahead < count)
                _mm_prefetch(reinterpret_cast<const char*>(&group.visuals[order[k + ahead]]->vis), _MM_HINT_T0);

            const u32 i = order[k];
            const u64 bit = u64(1) << i;
            if (o.use_hom && !hom.visible(group.box(i), group.next_tests[i]))
                continue;
            dxRender_Visual* visual = group.visuals[i];
            const float cover = fades && (group.fading & bit) ? group.cover[i] : 1.f;
            const bool on_gpu = listing && (group.registered & bit);
            if (!(group.impostors & bit))
            {
                if (on_gpu)
                    da_gpu_trees_view_node(*this, group.nodes[i]);
                else
                    add_leaf(visual, cover);
                continue;
            }

            float distSQ;
            const float ssa = CalcSSA(distSQ, visual->vis.sphere.P, visual) * static_cast<FLOD*>(visual)->lod_factor;
            if (ssa < r_ssaLOD_A && !fill)
            {
                // Own threshold, not the shared one - see r_ssaVEG_DISCARD.
                if (ssa < r_ssaVEG_DISCARD)
                    continue;
                if (o.is_main_pass)
                    mapLOD.insert_anyway(distSQ, _LodItem({ ssa, visual }));
            }
            if (ssa <= r_ssaLOD_B && o.phase != CRender::PHASE_SMAP)
                continue;
            if (on_gpu)
            {
                da_gpu_trees_view_node(*this, group.nodes[i]);
                continue;
            }
            for (StaticScene::Part& part : std::span(statics.parts).subspan(group.first_part[i], group.part_count[i]))
            {
                const vis_data& vis = part.visual->vis;
                if (o.use_hom && !hom.visible(vis.box, part.next_test))
                    continue;
                if (fill || CalcSSA(distSQ, part.visual->vis.sphere.P, part.visual) > r_ssaDISCARD)
                    add_leaf(part.visual, cover);
            }
        }
    }
}

void R_dsgraph_structure::load(const xr_vector<CSector::level_sector_data_t>& sectors_data,
    const xr_vector<CPortal::level_portal_data_t>& portals_data)
{
    const auto portals_count = portals_data.size();
    const auto sectors_count = sectors_data.size();

    Sectors.resize(sectors_count);
    Portals.resize(portals_count);

    for (u32 idx = 0; idx < portals_count; ++idx)
    {
        auto* portal = xr_new<CPortal>();
        Portals[idx] = portal;
    }

    for (u32 idx = 0; idx < sectors_count; ++idx)
    {
        auto* sector = xr_new<CSector>();

        sector->unique_id = static_cast<IRender_Sector::sector_id_t>(idx);
        sector->setup(sectors_data[idx], Portals);
        Sectors[idx] = sector;
    }

    for (u32 idx = 0; idx < portals_count; ++idx)
    {
        auto* portal = static_cast<CPortal*>(Portals[idx]);

        portal->setup(portals_data[idx], Sectors);
    }
}

void R_dsgraph_structure::unload()
{
    for (auto* sector : Sectors)
        xr_delete(sector);
    Sectors.clear();

    for (auto* portal : Portals)
        xr_delete(portal);
    Portals.clear();
}

// sub-space rendering - main procedure
bool R_dsgraph_structure::build_subspace_static()
{
    gd_view = 0;
    gd_walk = 0;

    if (o.is_main_pass && (o.sector_id == IRender_Sector::INVALID_SECTOR_ID))
    {
        if (g_pWorld && g_pWorld->pHUD)
            add_viewer_parts(g_pWorld->pHUD->Hands_Parts());
        return false;
    }

    // Traverse sector/portal structure
    PortalTraverser.traverse(Sectors[o.sector_id], o.view_frustum, o.view_pos, o.xform, o.portal_traverse_flags, context_id);
    // The GPU-driven trees' view over the sectors just visited.
    gd_walk = u8(da_gpu_trees_view_begin(*this));

    // A cached lamp face: its statics are in the slot, its trees on the fill's list. The portal walk above stays - the
    // moving casters are tested against the sectors it reached.
    if (!psDeviceFlags.test(rsDrawStatic))
        ;
    else if (o.smap_cache == 2 && o.smap_trees)
    {
        for (dxRender_Visual* tree : *o.smap_trees)
        {
            float distSQ;
            if (CalcSSA(distSQ, tree->vis.sphere.P, tree) > r_ssaDISCARD)
                insert_static(tree);
        }
    }
    else
    {
        for (const CSector* sector : PortalTraverser.r_sectors)
            add_statics(*sector);
    }
    da_gpu_trees_view_end(*this);

    return true;
}

void R_dsgraph_structure::build_subspace_dynamic()
{
    const bool collect_dynamic_any = (o.spatial_types != 0) && psDeviceFlags.test(rsDrawDynamic);

    if (collect_dynamic_any)
    {
        if (o.dynamic_source)
        {
            // The same two tests q_frustum applies inside the tree - type mask, then the bounding
            // sphere against the frustum - so the result is exactly what the query would return.
            lstRenderables.clear();
            lstRenderables.reserve(o.dynamic_source->size());
            const u32 frustum_mask = o.view_frustum.getMask();
            for (ISpatial* spatial : *o.dynamic_source)
            {
                auto& data = spatial->GetSpatialData();
                if (0 == (data.type & o.spatial_types))
                    continue;
                u32 test_mask = frustum_mask;
                if (fcvNone == o.view_frustum.testSphere(data.sphere.P, data.sphere.R, test_mask))
                    continue;
                lstRenderables.push_back(spatial);
            }
        }
        else
        {
            // Traverse object database
            g_pGamePersistent->SpatialSpace.q_frustum(lstRenderables, o.spatial_types, o.view_frustum);
        }

        if (o.spatial_by_distance)
        {
            // Exact sorting order (front-to-back)
            lstRenderablesOrdered.resize(lstRenderables.size());
            const auto calculateDistances = [&](const TaskRange<size_t>& range)
            {
                const Prof::Zone zone("objects: distances");
                for (size_t index = range.begin(); index != range.end(); ++index)
                {
                    ISpatial* spatial = lstRenderables[index];
                    const Fvector& position = spatial->GetSpatialData().sphere.P;
                    const float deltaX = position.x - o.view_pos.x;
                    const float deltaY = position.y - o.view_pos.y;
                    const float deltaZ = position.z - o.view_pos.z;
                    lstRenderablesOrdered[index] =
                        std::make_pair(deltaX * deltaX + deltaY * deltaY + deltaZ * deltaZ, spatial);
                }
            };

            constexpr size_t minimumParallelRenderables = 512;
            if (TaskScheduler && TaskScheduler->GetWorkersCount() > 1 &&
                lstRenderables.size() >= minimumParallelRenderables)
            {
                xr_parallel_for(TaskRange<size_t>(0, lstRenderables.size(), 64), calculateDistances);
            }
            else
                calculateDistances(TaskRange<size_t>(0, lstRenderables.size()));

            std::sort(lstRenderablesOrdered.begin(), lstRenderablesOrdered.end(), [](const auto& left, const auto& right)
            {
                return left.first < right.first;
            });

            for (size_t index = 0; index != lstRenderables.size(); ++index)
            {
                lstRenderables[index] = lstRenderablesOrdered[index].second;
            }
        }

        u32 uID_LTRACK = 0xffffffff;
        if (o.is_main_pass) // temporary
        {
            if (o.phase == CRender::PHASE_NORMAL)
            {
                RImplementation.uLastLTRACK++;
                if (!lstRenderables.empty())
                    uID_LTRACK = RImplementation.uLastLTRACK % lstRenderables.size();

                // update light-vis for current entity / actor
                IGameObject* O = g_pWorld->CurrentViewEntity();
                if (O)
                {
                    CROS_impl* R = (CROS_impl*)O->ROS();
                    if (R)
                        R->update(O);
                }
            }
        }

        const bool collect_lights = o.spatial_types & STYPE_LIGHTSOURCE;

        // Determine visibility for dynamic part of scene
        for (u32 o_it = 0; o_it < lstRenderables.size(); o_it++)
        {
            ISpatial* spatial = lstRenderables[o_it];
            auto& data = spatial->GetSpatialData();
            const u32 type = data.type;

            if (collect_lights && (type & STYPE_LIGHTSOURCE))
            {
                if (!data.place.known())
                    continue;
                // lightsource
                light* L = (light*)spatial->dcast_Light();
                VERIFY(L);
                float lod = L->get_LOD();
                if (lod > EPS_L)
                {
                    if (RImplementation.HOM.visible(L->bounds(), L->next_test))
                        RImplementation.Lights.add_light(L);
                }
                continue;
            }

            if (!(type & STYPE_RENDERABLE) || !sees(data))
                continue;
            IRenderable* renderable = spatial->dcast_Renderable();
            VERIFY(renderable);
            RenderData& shown = renderable->GetRenderData();

            if (o.is_main_pass)
            {
                // Occlusion
                Fbox box;
                box.xform(shown.visual->getVisData().box, shown.xform);
                if (box.is_valid() && _valid(box) && !RImplementation.HOM.visible(box))
                    continue;

                // update light-vis for selected entity
                if (o_it == uID_LTRACK && renderable->renderable_ROS())
                {
                    // track lighting environment
                    CROS_impl* T = (CROS_impl*)renderable->renderable_ROS();
                    T->update(renderable);
                }

                for (const ScenePart& part : shown.proxy.draw(*renderable))
                    add_part(part, renderable);
            }
            else
            {
                // Traced by the sun's rays this frame: the shadow of its own model and of what it carries (the weapon in
                // its hands, its gear) comes from them; anything else it shows still casts here.
                const bool traced = o.rt_skip_moving && da_rt_traces_moving(renderable);
                for (const ScenePart& part : shown.proxy.draw(*renderable))
                {
                    if (!(part.flags & ScenePart::Unshadowed) && !(traced && da_rt_traced_visual(part.visual)))
                        add_part(part, nullptr);
                }
            }
        }

        if (g_pWorld && g_pWorld->pHUD)
        {
            if (o.is_main_pass)
                add_viewer_parts(g_pWorld->pHUD->Hands_Parts());
        }
    }

}

void R_dsgraph_structure::build_subspace()
{
    if (build_subspace_static())
        build_subspace_dynamic();

    // In first person the actor is dropped from the spatial database, so the query above can
    // never find it and its shadow has to be inserted into each shadow map by hand. The main
    // pass keeps its own z-prefill on PHASE_SMAP, hence the is_main_pass guard. A light he carries takes the body
    // but not the weapon and gear around the lamp (CActor::shadow_parts).
    if (o.phase == CRender::PHASE_SMAP && !o.is_main_pass && ps_r__actor_shadow && g_pWorld && g_pWorld->pHUD &&
        !(o.rt_skip_moving && da_rt_traces_actor()))
    {
        // The left-handed hud: he casts as a left-hander, his mirrored casters with their front faces flipped.
        o.mirror_winding |= g_hud_mirror < 0.f;
        for (const ScenePart& part : g_pWorld->pHUD->Actor_Shadow_Parts(o.view_pos, o.carried_light))
            add_part(part, nullptr);
    }
}
} // namespace xray::render
