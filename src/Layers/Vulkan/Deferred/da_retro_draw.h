// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The eyes and the sheets that return the light of a lamp (docs/dead-air/SPECULAR.md, "Eyes and signs"), as the main view
// has noted them (Render/da_retro.h). The sheets are drawn over the G-buffer with every batch of lamps, their light added to
// the accumulator; the eyes over the combined scene, from the light grid. Without a lamp whose light may return neither
// draws anything.
#pragma once

#include "Layers/Vulkan/Render/RetroLight.h"

#include <span>

namespace xray::render
{
class CBackend;

// The sheets under the lamps of one batch, in the space of the view: called with the records of the lamps and their maps
// bound as da_lv_draw binds them.
void da_retro_draw_sheets(CBackend& cmd_list, std::span<const retro::Lamp> lamps);
// The eyes some lamp shows, uploaded for the draw: how many there are.
u32 da_retro_light_eyes(CBackend& cmd_list);
// Them, into the scene with its depth.
void da_retro_draw_eyes(CBackend& cmd_list, u32 count);

// A level load, a new render target: the buffer and the shaders go, made again at the next draw.
// The shaders are made as a level comes up, not in the frame of the first lamp.
void da_retro_level_load();
void da_retro_reset();
} // namespace xray::render
