// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The depth's pyramids (r3\da_hzb_spd.cs). The culling one (r3\da_hzb.h; docs/dead-air/GRASS.md, "Occlusion") is built
// between the draws of the G-buffer stage from the depth drawn so far and read by the compute passes that cull against it -
// the trees' cut after the opaque world, the blades' generation after every opaque surface but them, the lamps' test after
// them all. The marches' one (r3\da_march.h; docs/dead-air/SSR.md) is of the finished depth.
#pragma once

namespace xray::render
{
class CBackend;

// The pyramid of the depth as it stands (immediate context, in the G-buffer stage): false without one (the
// texture failed), and the culling passes then cull nothing by it.
bool da_hzb_build(CBackend& cmd_list);
// One build a frame, shared by the passes that take what was drawn before the first of them (da_hzb.cpp).
bool da_hzb_build_stage(CBackend& cmd_list);
// The pyramid's constants for a compute pass (r3\da_hzb.h: da_hzb, da_hzb_lv, da_hzb_view, da_hzb_proj, da_hzb_proj2) and
// its texture in compute slot `slot`; `on` false sets the test off. Within the pass's dispatch, after its constants.
void da_hzb_bind(CBackend& cmd_list, u32 slot, bool on);
// The pass's slot free again, after its dispatch.
void da_hzb_unbind(CBackend& cmd_list, u32 slot);
// The frame's last pyramid kept for the next frame, with the camera it was built under (the end of the G-buffer stage):
// the cluster hierarchy's first pass tests against it (da_clusters.cpp, the two passes of the main view).
void da_hzb_keep_previous(CBackend& cmd_list);
// The last frame's pyramid: whether there is one of this size, and bound like da_hzb_bind with its own camera.
bool da_hzb_bind_previous_ready();
void da_hzb_bind_previous(CBackend& cmd_list, u32 slot);
// The finished depth's pyramid of nearest and farthest depths, which the screen-space marches walk: built by the frame's
// first asker (immediate context, after the G-buffer stage; it unbinds the depth target), null when its texture failed.
gvk::ShaderResourceView* da_hzb_range(CBackend& cmd_list);
// Its texture's name for a blender's pass.
constexpr pcstr da_hzb_range_name = "$user$da_hzb_range";
// The textures and the passes, at the renderer's shutdown.
void da_hzb_destroy();
} // namespace xray::render
