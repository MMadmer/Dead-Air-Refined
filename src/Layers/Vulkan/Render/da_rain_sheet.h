// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

namespace xray::render
{
class CBackend;

// The sheet of what falls round the camera (docs/dead-air/WEATHER.md): the streaks of the rain, the flakes, the snow the
// wind lifts, and the crowns where the rain lands. The graphics card places, shelters and culls every one of them
// against the rain's map of the sky (r3_R_rain.cpp); the processor keeps only how far each of a few speeds has fallen.
// On the main thread, all of it.
void da_rain_sheet_create(); // as a level loads
void da_rain_sheet_destroy();
// Something falls this frame, and it can be drawn.
bool da_rain_sheet_falls();
// How far round the camera the map must reach for the drops and the ways they came down, metres.
float da_rain_sheet_reach();
// After the rain's map of the frame; the draws are the forward passes'.
void da_rain_sheet_run(CBackend& cmd);
void da_rain_sheet_draw(CBackend& cmd);
} // namespace xray::render
