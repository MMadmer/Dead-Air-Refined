#pragma hlsl 2021
#ifndef DA_TORCH_BEAM_H
#define DA_TORCH_BEAM_H

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The beam of an electric torch, computed from the angle to its axis in place of the two stock torch cookies
// (light.cpp, light::set_texture; docs/dead-air/LIGHT_VOLUMES.md): a soft hot spot, the spill of the reflector round it
// down to the cone's edge, and a trace of the reflector's rings. The shapes carry the light the cookies did: the same
// brightness in the middle, the same mean over the cone.

// d2: the squared distance from the lamp, axial: its part along the beam, cos_half: the cosine of the half cone.
// wide: the headlamp's broad hot spot (internal\torch1), else the hand torch's narrow one
// (internal\internal_light_torch_r2). 0 from the cone's edge on.
float da_torch_beam(bool wide, float d2, float axial, float cos_half)
{
	const float a2 = axial * axial;
	const float c2 = cos_half * cos_half;
	// tan^2 of the angle over tan^2 of the half cone: 0 on the axis, 1 at the edge. Finite for the cone of no width the
	// scripts give a torch without a lamp in the hand.
	const float q = (d2 - a2) * c2 / (a2 * (1.0f - c2) + 1e-6f);
	const float3 shape = wide ? float3(42.0f, 0.551f, 0.399f) : float3(240.0f, 0.727f, 0.193f);
	const float edge = saturate(1.25f - 1.25f * q);
	return edge * edge * (3.0f - 2.0f * edge) *
		(shape.y / (1.0f + shape.x * q * q) + shape.z + 0.017f * cos(22.0f * q));
}

#endif // DA_TORCH_BEAM_H
