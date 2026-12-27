#pragma hlsl 2021
#ifndef DA_RETRO_EYES_H
#define DA_RETRO_EYES_H

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// An eye that returns light, from da_retro_eyes.vs to da_retro_eyes.ps.
struct v2p_retro_eye
{
	float2 disc : TEXCOORD0;	// 1 at its edge
	nointerpolation float4 light : TEXCOORD1;	// at the frame's exposure; how many pixels the half of the disc's short way is
	float4 hpos : SV_Position;
};

#endif // DA_RETRO_EYES_H
