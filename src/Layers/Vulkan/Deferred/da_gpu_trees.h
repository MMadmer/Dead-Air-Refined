// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// GPU-driven vegetation (docs/dead-air/render-features/gpudriven.md): the level's tree instances in a
// GPU registry, culled and drawn through ExecuteIndirect per view. Inert with r__gpu_driven 0.
#pragma once

namespace xray::render
{
class CBackend;
class CSector;
class dxRender_Visual;
class FTreeVisual;
struct SPass;
struct R_dsgraph_structure;
namespace R_dsgraph
{
struct mapNormalItems;
}

// The registry is built and in use this session (r__caps gd=).
bool da_gpu_trees_live();
// level_Load after LoadOverlayVisuals, level_Unload before the sectors go.
void da_gpu_trees_level_load();
void da_gpu_trees_level_unload();
// Top of CRender::Calculate (main thread, before any graph build): applies a changed r__gpu_driven (or a
// changed auto decision, da_offload.h) and zeroes the frame's CPU stats slot.
void da_gpu_trees_apply_switch();
// Top of CRender::Render after GpuTimers.FrameBegin(): the wind state of this frame.
void da_gpu_trees_frame_begin(CBackend& cmd_list);
// The ray tracing lane classified its visuals: refresh the per-instance rt_static bits.
void da_gpu_trees_refresh_flags();

// render_graph: the registry draws this tree (its wind is integrated at the frame's start).
bool da_gpu_trees_draws(const FTreeVisual* tree);
// render_graph, after set_Pass(pass): draws the registered trees among the pass's items and takes
// them out of items. True when it drew (the pass has to be set again for the rest). The views whose
// build culled the nodes on the CPU (r__gpu_driven 2, local light faces, a view list that did not fit)
// draw this way.
bool da_gpu_trees_draw_pass(CBackend& cmd_list, SPass* pass, R_dsgraph::mapNormalItems& items, u32 phase);

// How a view's build treats the registry's nodes.
enum class DaGpuTreeWalk : u8
{
    cpu, // like any other leaves (they draw through da_gpu_trees_draw_pass)
    skip, // the GPU tests them (shadow views)
    main, // the main view: the CPU decides nodes (R_dsgraph_structure::add_statics), the GPU instances
};
// build_subspace_static after the portal traversal: sets up the view (R_dsgraph_structure::gd_view).
DaGpuTreeWalk da_gpu_trees_view_begin(R_dsgraph_structure& graph);
// The main view: the walk kept this node.
void da_gpu_trees_view_node(R_dsgraph_structure& graph, u32 node);
// build_subspace_static at its end: the view's list is complete.
void da_gpu_trees_view_end(R_dsgraph_structure& graph);
// render_graph(0) after its CPU passes: the view's cull and ExecuteIndirects (once per build).
void da_gpu_trees_view_render(R_dsgraph_structure& graph);

// The registry's node of a visual of the level, u32(-1) for one it does not hold.
u32 da_gpu_trees_node(const dxRender_Visual* visual);
} // namespace xray::render
