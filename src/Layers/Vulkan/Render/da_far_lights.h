// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The torches and camp fires beyond the online radius (docs/dead-air/EFFECTS.md): points of light added to the picture in
// one draw. They light nothing. Main thread.
#pragma once

#include "xrEngine/Render.h"

namespace xray::render
{
class CBackend;

void da_far_lights_level_load();
void da_far_lights_show(std::span<const FarLight> lights);
void da_far_lights_draw(CBackend& cmd);
void da_far_lights_destroy();
} // namespace xray::render
