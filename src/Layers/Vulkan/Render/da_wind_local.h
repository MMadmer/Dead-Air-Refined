// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The plants under the local sources of wind (docs/dead-air/MODDING.md, "Wind"; r3\da_wind_local.h): two volumes of
// springs round the camera that a compute pass moves by the frame's sources (env::WindFrame::sources). Whatever bends a
// plant reads one texel, so a hundred blasts, anomalies and rotors cost what one does.
#pragma once

namespace xray::render
{
class CBackend;

// The pass is compiled as a level loads and not at the first blast; the volumes are made at the first need.
void da_wind_local_level_load();
// Top of CRender::Calculate, before any plant is picked: what the frame's pass will move, and the volumes' names on
// their textures of the frame. Every list of the frame is recorded after it.
void da_wind_local_begin();
// CRender::Render, immediate context, before anything that bends a plant.
void da_wind_local_run(CBackend& cmd);
void da_wind_local_destroy();

// The middle of the volumes, w: 1 while they hold anything; prev: as the previous frame drew with them.
Fvector4 da_wind_local_place(bool prev);
// The volumes hold something within `radius` of a point (after begin, any thread).
bool da_wind_local_reaches(const Fvector& pos, float radius, bool prev);
} // namespace xray::render
