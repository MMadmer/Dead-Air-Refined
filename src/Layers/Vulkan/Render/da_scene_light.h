// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The light of the sky and the haze as combine_1 takes them. Whatever else shades or fogs as the frame does - the particles,
// the traced hits - takes the same vectors.
#pragma once

namespace xray::render
{
// The sky's light, w the blend of the two weathers; the ambient, w 0.
Fvector4 da_scene_env();
Fvector4 da_scene_ambient();

// Where the haze begins and where it is whole, metres (Blender_Recorder_StandartBinding.cpp).
void da_fog_bounds(float& near_m, float& far_m);
// The constants of the haze by their names: fog_params, da_fog, da_fog2, da_sky_tint.
Fvector4 da_scene_fog_params();
Fvector4 da_scene_fog();
Fvector4 da_scene_fog2();
Fvector4 da_scene_sky_tint();

// How far an overcast darkens the sky, 0..1 (Blender_Recorder_StandartBinding.cpp).
float da_sky_overcast();
} // namespace xray::render
