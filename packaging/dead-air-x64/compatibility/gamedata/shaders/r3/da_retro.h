#pragma hlsl 2021
#ifndef DA_RETRO_H
#define DA_RETRO_H

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What returns the light of a lamp to the one who bears it: eyes of animals and road signs (da_retro_draw.cpp;
// docs/dead-air/SPECULAR.md, "Eyes and signs"). The view is mirrored about the normal, and an ordinary microfacet lobe is
// taken of it and the lamp. The numbers and the lobe are RetroLight.h's: change both or neither.

#define DA_RETRO_LAMPS		4	// of an eye or of one draw of a sheet
#define DA_RETRO_PARTS		8	// of a picture
#define DA_RETRO_EDGE		15.0f	// where the lobe ends, in its width

// EyeRecord, bytes:
//  0 place    in the world; the width of the lobe
//  16 wide    half of the disc along its long way; how many pixels the half of its short way is
//  32 narrow  half of the disc along its short way
//  48 light   the share of the light it returns, by its colour
//  64 lamps   the number of the lamp in s_da_lights and one, 0 past the last | its share that reaches the eye << 16
#define DA_RETRO_EYE_STRIDE	80u

// tan^2 of the angle between the normal and the half vector, L and V the unit ways to the lamp and to the viewer. Of the
// mirrored view only the part along the surface changes its sign, so that the half vector is the difference of the two
// ways along the surface and their sum across it: next to the line of view that keeps the digits a cosine would lose.
float da_retro_half_angle(float3 N, float3 L, float3 V)
{
	const float3 D = L - V;
	const float3 along = D - N * dot(N, D);
	const float across = dot(N, L) + dot(N, V);
	return dot(along, along) / max(across * across, 1e-6f);
}

// The share of the light at tan^2 of the angle.
float da_retro_lobe(float t, float width)
{
	const float k = 1.0f / (1.0f + t / width);
	return max(k * k - 1.0f / 256.0f, 0.0f) * (256.0f / 255.0f);
}

#endif // DA_RETRO_H
