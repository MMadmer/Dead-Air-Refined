#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The materials of the Vulkan renderer, physically based (docs/dead-air/VULKAN_RENDERER.md, "Materials"). A pixel's
// material is its base colour (the G-buffer's albedo), its roughness (the G-buffer's gloss through the smoothness s
// lmodel.h reads: perceptual roughness 1 - 0.8 s), its metalness and its reflectance at normal incidence, f0:
// - a material set (TEXTURE_MAPS.md) marks its pixels in the G-buffer and writes its roughness into the gloss and its
//   metalness into the metal bit (gbuffer_pack.h); it reflects as a dielectric of f0 da_pbr.y or, as a metal, by its base colour,
//   and a metal has no diffuse;
// - a stock material was painted for the stock light model: it keeps its diffuse and the strength of the reflection
//   its gloss gives (lmodel.h), and the share of its texture's "metal" slices of s_material (Phong-Metal,
//   Metal-OrenNayar), scaled by da_pbr.x, gives that reflection the hue of its base colour. The stock picture keeps
//   its brightness; its metals reflect in their colour.
// The light passes accumulate the specular as one number at the luminance of f0 (lmodel.h); combine_1.ps gives it the
// hue. Included by lmodel.h (da_spec).
#ifndef DA_PBR_H
#define DA_PBR_H


#include "da_light_units.h"
#include "da_dither.h"

#include "da_material_codes.h"
#include "da_wet_glint.h"

// da_pbr (cl_da_pbr): x the hue a stock material's reflection takes per unit of its metal slices' share, y the f0 of
// a set's dielectric, z the frame & 63 (the dither of a set's metal bit), w unused.
static const float4 da_pbr = da_frame.da_pbr;

// (1 - c)^5 of Schlick's Fresnel.
float da_pow5(float c)
{
	const float c2 = c * c;
	return c2 * c2 * c;
}

// The share of the "metal" slices in a stock material: its texture's material value t (0..4) names a pair of slices
// and the weight between them, Phong-Metal from 2 to 3 and Metal-OrenNayar from 3 to 4.
float da_code_metal(float m)
{
	return saturate(1.0f - abs(m * 4.0f - 3.5f));
}

// A material's share of the diffuse taken away (metal), its f0 per channel and whether that f0 has a hue. albedo is
// the G-buffer's as stored (sRGB-encoded): its square is the linear base colour a metal reflects.
void da_pbr_material(float m, float set, float metal_bit, float gloss, float3 albedo, out float metal, out float3 f0,
	out bool hued)
{
	const float3 lin = albedo * albedo;
	[flatten] if (set > 0.5f)
	{
		metal = metal_bit;
		f0 = lerp(da_pbr.yyy, lin, metal);
		hued = metal > 0.0f;
	}
	else
	{
		// The base colour's hue at the luminance of one, so the reflection keeps its strength.
		const float share = da_pbr.x * da_code_metal(m);
		const float3 hue = min(lin / max(dot(lin, DA_LUMINANCE), 1e-4f), 4.0f);
		f0 = min(gloss * da_spec.y, da_spec.z) * lerp(1.0f.xxx, hue, share);
		metal = 0.0f;
		hued = share > 0.0f;
	}
}

// The pixel's material as the light passes and combine_1.ps take it (da_pbr_pixel).
static float da_px_set = 0.0f;
static float da_px_metal = 0.0f;
static float3 da_px_f0_rgb = 0.0f;
static bool da_px_hued = false;

// Called by a light pass after it read the G-buffer: lmodel.h's specular then reflects by this pixel's f0.
void da_pbr_pixel(gbuffer_data gbd)
{
	da_px_set = gbd.set;
	da_pbr_material(gbd.mtl, gbd.set, gbd.metal, gbd.gloss, gbd.C, da_px_metal, da_px_f0_rgb, da_px_hued);
	// An f0 without a hue exactly as lmodel.h has always taken it; one with a hue at its luminance.
	da_px_f0 = da_px_hued ? dot(da_px_f0_rgb, DA_LUMINANCE) : da_px_f0_rgb.x;
	da_wet_film_pixel(gbd);
}

// What turns the lights' highlight of a hued pixel from f0's luminance into its colour (combine_1.ps): Schlick per
// channel over Schlick at the luminance, at the peak of the lobe, where H is N and l.h is n.v. The grazing rise stays
// white and the luminance stays the light passes' own.
float3 da_pbr_light_tint(float nv)
{
	const float f90 = saturate(50.0f * da_px_f0);
	const float fw = da_pow5(1.0f - nv);
	return (da_px_f0_rgb + (f90 - da_px_f0_rgb) * fw) / max(da_px_f0 + (f90 - da_px_f0) * fw, 1e-4f);
}

// The G-buffer gloss of a set's perceptual roughness r (TEXTURE_MAPS.md): its smoothness gives 1 - 0.8 s = r. A
// roughness under 0.2 is taken as 0.2, the floor of DOOM's lobe (lmodel.h).
float da_pbr_gloss(float r)
{
	return saturate((1.0f - r) * 1.25f) / max(da_spec.w, 1e-3f);
}

// The metal bit of a set's pixel: a blend between metal and not is a share of the pixels (da_dither.h).
uint da_pbr_metal_bit(float metal, float2 pix)
{
	return metal > da_dither_cut(pix + 5.588238f * da_pbr.z) ? 1u : 0u;
}

#endif // DA_PBR_H
