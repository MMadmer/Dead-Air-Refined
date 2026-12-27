// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The level's collision mesh on the GPU and the top-down products rasterised from it (docs/dead-air/SNOW.md):
// the near window of the topmost non-passable surface (Htop) that the snow sits on. The grass rasterises
// its own ground (the stock slot-box rule) from the same upload.
#pragma once

struct SSnowField;

namespace xray::render
{
class CBackend;

// The collision triangles of the level as raw SRVs: verts = float3 per vertex (12 B), tris = uint4 per
// triangle (i0, i1, i2, flags) with flags bits 0-15 the GMLib material index, bit 16 passable, bit 17 water
// (liquid and passable, and drawn as water: env/DrawnWater.h), bit 18 road (asphalt / gravel /
// concrete, rails excluded).
struct DaGroundCdb
{
    gvk::ShaderResourceView* verts = nullptr;
    gvk::ShaderResourceView* tris = nullptr;
    u32 tri_count = 0;
    Fbox bounds{};
};

// r2_loader: after the level's geometry and CDB exist / before they go.
void da_ground_level_load();
void da_ground_level_unload();
// Immediate context, once per frame before the snow and grass passes: re-rasterises the window strips the
// camera moved into; nothing while the snow has nothing to draw (da_snow_depth_active), the whole window on
// the frame it comes back.
void da_ground_frame_prepare(CBackend& cmd_list);
// False while there is no level upload.
bool da_ground_cdb(DaGroundCdb& out);
// The near Htop window (world y of the topmost non-passable surface, R32F, toroidal), never null while a
// level is loaded; uv = frac(world.xz * xf.xy + xf.zw).
Fvector4 da_ground_top_xf();

// QA: the window's texels along a line, read back on the next frame (r__snow_window_probe x z dx dz count).
void da_ground_window_probe(pcstr args);
// Constants of the window for the snow shaders: win = (centre x, centre z, half-size the window holds
// valid data for, blend band to the level base), win2 = (texels per side, texels per metre, 0, 0).
// False while there is no window.
bool da_ground_window(Fvector4& win, Fvector4& win2);
// The window size of preset 0..4 (minimum..extreme); applied at the next frame. da_snow_apply_preset
// forwards here.
void da_ground_apply_preset(u32 preset);
// Renderer shutdown (CRender::destroy): every GPU object and named texture goes. da_snow_destroy calls it.
void da_ground_destroy();
// The snow shells (the snow on roofs, decks, vehicles, crates): built from the collision's faces that look up when
// the snow comes (da_snow.cpp, off the main thread, while it holds the field: da_snow_field_read_begin), taken in on
// the main thread, drawn by chunks in the view and the reach (the caller has set the shell pass and its constants).
struct DaGroundShells;
DaGroundShells* da_ground_shells_build(const SSnowField& f);
// Off the main thread, the field let go of: the shells' buffers.
void da_ground_shells_upload(DaGroundShells* shells);
// The main thread: the shells take the drawn ones' place (and the object goes).
void da_ground_shells_adopt(DaGroundShells* shells);
// Any thread: shells nobody takes.
void da_ground_shells_discard(DaGroundShells* shells);
// The snow has gone (da_snow.cpp): its shells and the window go back to the driver; the window is made again on the
// first snowy frame.
void da_ground_snow_release();
// Returns the chunks drawn.
u32 da_ground_shells_render(CBackend& cmd_list, float reach);
} // namespace xray::render
