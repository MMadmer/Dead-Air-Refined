#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The cut of a surface's pixels by a share: what a share of a pixel cannot say in the G-buffer (a decal's cover, a
// material set's metal, a code between two codes), a share of the pixels says. Interleaved gradient noise (Jimenez 2014)
// that turns with the frame is the mean once a temporal filter resolves it; without one it is a still grain of dots over
// everything it cuts, so the cut is then one edge at the middle.

#ifndef DA_DITHER_H
#define DA_DITHER_H

#include "da_sampling.h"
#include "shared\frame_constants.h"

// da_dither.x: 1 while a temporal filter resolves the frame (r2.cpp). It is read where it is asked for and has no name
// outside: the traced passes include this file and have no block of the frame.
bool da_dither_resolved()
{
	return da_frame.da_dither.x > 0.5f;
}

// pix: the pixel, its frame's turn added.
float da_dither_cut(float2 pix)
{
	return da_dither_resolved() ? da_ign(pix) : 0.5f;
}

#endif // DA_DITHER_H
