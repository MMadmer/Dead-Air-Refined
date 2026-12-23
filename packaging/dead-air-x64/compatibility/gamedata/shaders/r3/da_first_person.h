#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Whether a pixel is the first-person hands' or what they hold. They are drawn with their own projection into the top
// slice of the depth range (CRender::rmNear), so the hardware depth tells them; the view depth of their G-buffer is the
// true one, which a wall leant against has as well.
#ifndef DA_FIRST_PERSON_H
#define DA_FIRST_PERSON_H

#ifndef USE_MSAA
Texture2D s_depth_copy;	// the depth of the finished G-buffer (CRenderTarget::copy_depth)
#endif
uniform float4 da_hud_light2;	// x: the depth the slice ends at; the rest is da_hud_light.h's

// Nothing held reaches farther, metres: beyond it the depth is not read.
#define DA_FIRST_PERSON_REACH	3.0f

// By the hardware depth of a pixel being drawn (SV_Position.z).
bool da_first_person_depth(float depth) { return depth < da_hud_light2.x; }

bool da_first_person(int2 pixel, float view_z)
{
#ifdef USE_MSAA
	// A multisampled depth has no copy: the longest held item's reach decides.
	return view_z < 1.1f;
#else
	[branch] if (view_z > DA_FIRST_PERSON_REACH)
		return false;
	return da_first_person_depth(s_depth_copy.Load(int3(pixel, 0)).x);
#endif
}

#endif // DA_FIRST_PERSON_H
