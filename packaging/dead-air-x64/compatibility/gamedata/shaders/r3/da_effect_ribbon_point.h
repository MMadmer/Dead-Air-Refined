#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A point of a ribbon of an effect, as its record lies in memory (Show.cpp).
#ifndef DA_EFFECT_RIBBON_POINT_H
#define DA_EFFECT_RIBBON_POINT_H

struct RibbonPoint
{
	float3 pos;
	float width;
	uint2 color;			// halves
	uint2 material;
	uint2 facing;			// nothing when it is the eye it faces; the twist
	float along;
	uint ribbon;
	float order;
	uint draw;
	uint2 unused;
};

#endif
