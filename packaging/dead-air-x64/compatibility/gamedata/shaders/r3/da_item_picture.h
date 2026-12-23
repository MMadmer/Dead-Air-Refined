#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The pictures of the inventory's items (Render/da_item_pictures.cpp): the small G-buffer one model was drawn into, in
// the view of an orthographic camera that looks along z, y up.
#ifndef DA_ITEM_PICTURE_H
#define DA_ITEM_PICTURE_H

// Samples along a side of the picture's pixel.
#define DA_ITEM_SAMPLES 3

Texture2D s_item_position;	// the packed layout: the normal, the depth, the material word (gbuffer_pack.h)
Texture2D s_item_normal;	// the plain layout's normal
Texture2D s_item_colour;
Texture2D s_item_depth;

uniform float4 da_item_view;	// the picture's pixels, a sample's side and the depth range in the view's units

struct da_item_v2p
{
	nointerpolation float gain : TEXCOORD0;	// the exposure of the whole picture
	float4 hpos : SV_Position;
};

// The stored albedo is encoded: its square is the linear one (da_pbr.h).
float3 da_item_albedo(int2 at)
{
	const float3 c = s_item_colour.Load(int3(at, 0)).rgb;
	return c * c;
}

#endif // DA_ITEM_PICTURE_H
