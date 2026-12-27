#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The rain on characters, corpses, weapons and items: cloth and leather darken, their surface takes a sheen and drops
// stand on it. How wet the object is comes from the engine (the draw's L_material.z, CROS_impl::update_wetness): it
// stood in the rain, or it did not, and it dries over minutes. The drops lie in the bind pose of the model, so they stay
// on the sleeve that bends and turns. Included by the G-buffer shaders of the models (DA_MODEL_WET), which the
// full-screen wet pass (rain_patch_normal.ps) leaves out.
#ifndef DA_WET_MODEL_H
#define DA_WET_MODEL_H

#include "da_wetness.h"
#include "da_wet_glint.h"

// Metres of the bind pose: one drop to a cell, 1.5 to 3.5 mm in radius.
#define DA_BEAD_CELL	0.013f

float3 da_bead_hash(float3 p)
{
	p = frac(p * float3(0.1271f, 0.3117f, 0.0747f) + float3(0.13f, 0.71f, 0.37f));
	p += dot(p, p.yzx + 34.23f);
	return frac(float3(p.x * p.y, p.y * p.z, p.z * p.x));
}

// The drop of the cell round the point: xyz the slope of its height along the bind pose's axes, w its cover. wet
// decides how many cells hold one. In the rain a drop grows for some ten seconds and runs off, the next takes its
// place; afterwards they stand, and fewer are left as the object dries. A whole number of lives per wrap of the
// clock (da_wet_params.w). rain: what falls there now.
float4 da_bead(float3 bind, float wet, float rain)
{
	const float3 g = floor(bind / DA_BEAD_CELL);
	const float3 h = da_bead_hash(g);
	[branch] if (h.x > wet)
		return 0.0f;
	const float life = frac(da_wet_params.w * 0.0625f + h.y);
	const float size = lerp(1.0f, saturate(life * 1.6f + 0.2f) * saturate((1.0f - life) * 16.0f), saturate(rain * 4.0f));
	const float r = (0.0015f + 0.0020f * h.z) * size;
	const float3 c = (g + 0.5f + (h.yzx - 0.5f) * 0.45f) * DA_BEAD_CELL;
	const float3 d = bind - c;
	const float q = 1.0f - dot(d, d) / max(r * r, 1e-9f);
	[branch] if (q <= 0.0f)
		return 0.0f;
	// The height 0.4 r q^2 of a drop that wets the cloth: level at its rim and at its top.
	return float4(d * (-1.6f * q / max(r, 1e-5f)), saturate(q * 3.0f));
}

// C the albedo, gloss and N (view space) of the pixel at the view position P and the hardware depth depth; porosity as
// da_porosity gives it. model: what the model's vertex shader says, the bind pose and how wet the object is.
void da_wet_model(float4 model, float3 P, float depth, float porosity, inout float3 C, inout float gloss, inout float3 N)
{
	[branch] if (model.w <= 0.004f)
		return;
	const float3 bind = model.xyz;
	const float3 bx = ddx(bind), by = ddy(bind);
	const float3 px = ddx(P), py = ddy(P);
	// Under a vertex shader that says neither (a mod's) the bind pose stands still: the model stays dry.
	const float foot = max(dot(bx, bx), dot(by, by));
	[branch] if (!(foot > 0.0f))
		return;

	// Rain falls on the shoulders, runs down the sides and leaves the undersides.
	const float wet = model.w * saturate(0.6f + 0.6f * dot(N, da_wet_film.yzw));
	// The first-person hands fill the screen: soaked black and shining they read as dirt and as a smeared lens.
	const float held = da_first_person_depth(depth) ? 0.55f : 1.0f;

	float cover = 0.0f;
	// A drop under two pixels wide is noise.
	const float near_k = saturate(1.5f - sqrt(foot) / 0.0022f);
	[branch] if (near_k > 0.0f)
	{
		const float4 bead = da_bead(bind, wet * (1.0f - 0.45f * porosity), da_wet_at_view(P).w);
		cover = bead.w * near_k;
		// The slope carried from the bind pose to the view by the pixel's own derivatives (Mikkelsen 2010).
		const float3 rx = cross(py, N);
		const float3 ry = cross(N, px);
		const float det = dot(px, rx);
		const float3 grad = (dot(bead.xyz, bx) * rx + dot(bead.xyz, by) * ry) * (det < 0.0f ? -1.0f : 1.0f);
		N = normalize(max(abs(det), 1e-12f) * N - grad * near_k);
	}

	const float dark = wet * (0.30f + 0.60f * porosity) * held;
	C *= da_wet_darken_k(C, dark) * (1.0f - 0.10f * cover);
	// The film's sheen; none along the silhouette, where the sky's grazing reflection drew a white outline.
	const float facing = saturate(-dot(N, normalize(P)) * 4.0f);
	gloss = saturate(gloss + (wet * (0.13f - 0.06f * porosity) + 0.16f * cover) * facing * held);
}

#endif // DA_WET_MODEL_H
