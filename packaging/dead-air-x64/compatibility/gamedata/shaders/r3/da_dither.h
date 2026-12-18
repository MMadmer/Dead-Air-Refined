// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The cut of a surface's pixels by a share: what a share of a pixel cannot say in the G-buffer (a decal's cover, a
// material set's metal, a code between two codes), a share of the pixels says. Interleaved gradient noise (Jimenez 2014)
// that turns with the frame is the mean once a temporal filter resolves it; without one it is a still grain of dots over
// everything it cuts, so the cut is then one edge at the middle.

#ifndef DA_DITHER_H
#define DA_DITHER_H

#ifdef GRIZZLY_VULKAN
// x: 1 while a temporal filter resolves the frame (r2.cpp).
uniform float4 da_dither;
#endif

bool da_dither_resolved()
{
#ifdef GRIZZLY_VULKAN
	return da_dither.x > 0.5f;
#else
	return true;
#endif
}

// pix: the pixel, its frame's turn added.
float da_dither_cut(float2 pix)
{
	const float ign = frac(52.9829189f * frac(dot(pix, float2(0.06711056f, 0.00583715f))));
	return da_dither_resolved() ? ign : 0.5f;
}

#endif // DA_DITHER_H
