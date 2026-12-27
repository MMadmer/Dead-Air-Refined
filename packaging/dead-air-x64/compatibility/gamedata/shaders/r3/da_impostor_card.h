#pragma hlsl 2021
#ifndef DA_IMPOSTOR_CARD_H
#define DA_IMPOSTOR_CARD_H

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// An impostor as it is drawn (docs/dead-air/CLUSTERS.md "Impostors"): a card across the ball round the model, on which
// every pixel finds for itself where its ray meets the pictures. All of it is reckoned in the model's space, the eye
// too, so one card serves the main view, the sun's maps and the lamps'. Included after common.h, by a vertex shader
// after da_draw_record.h.

#include "da_impostor.h"

struct impostor_card
{
	float3	at								: TEXCOORD0;	// of the plane across the middle of the model
	nointerpolation float4	eye				: TEXCOORD1;	// w 1; w 0: the way of the parallel rays
	nointerpolation float4	middle			: TEXCOORD2;	// w the place in the atlas; a shell's DA_IMPOSTOR_PLACES more
	nointerpolation float4	reach			: TEXCOORD3;	// half the box; w half the side of a picture
	nointerpolation float4	depth_z			: TEXCOORD4;	// the rows of the view that make the depth
	nointerpolation float4	depth_w			: TEXCOORD5;
};

#ifdef DA_DRAW_RECORD_H

struct v_impostor
{
	float4	middle	: POSITION;		// w the radius
	float4	reach	: TEXCOORD0;	// half the box, w the place
};

impostor_card	impostor_corner	(v_impostor v, uint corner, out float4 hpos)
{
	const float4 X = m_WVP[0], Y = m_WVP[1], Z = m_WVP[2], W = m_WVP[3];
	const float3 middle = v.middle.xyz;
	const float radius = v.middle.w;
	const bool shell = v.reach.w >= float(DA_IMPOSTOR_PLACES);

	// The eye is where x, y and w vanish together; parallel rays meet nowhere, and what is left is their way.
	const float3 yw = cross(Y.xyz, W.xyz), wx = cross(W.xyz, X.xyz), xy = cross(X.xyz, Y.xyz);
	const float3 met = -(X.w * yw + Y.w * wx + W.w * xy);
	float3 ahead;
	float spread = radius;
	impostor_card o;
	if (dot(W.xyz, W.xyz) < 1e-10f)
	{
		ahead = normalize(met);
		if (dot(Z.xyz, ahead) < 0.0f)
			ahead = -ahead;
		o.eye = float4(ahead, 0.0f);
	}
	else
	{
		o.eye = float4(met / dot(X.xyz, yw), 1.0f);
		const float3 away = middle - o.eye.xyz;
		const float distance_sq = dot(away, away);
		ahead = away / sqrt(distance_sq);
		// The cone round the ball is wider than the ball where it crosses its middle.
		spread *= sqrt(distance_sq / max(distance_sq - radius * radius, 0.01f * distance_sq));
	}
	const float3 side = normalize(cross(abs(ahead.y) < 0.9f ? float3(0.0f, 1.0f, 0.0f) : float3(1.0f, 0.0f, 0.0f), ahead));
	const float2 to = float2(corner & 1u, (corner >> 1) & 1u) * 2.0f - 1.0f;
	o.at = middle + (side * to.x + cross(ahead, side) * to.y) * spread;
	o.middle = float4(middle, v.reach.w);
	o.reach = float4(v.reach.xyz, shell ? max(v.reach.x, max(v.reach.y, v.reach.z)) : radius);
	o.depth_z = Z;
	o.depth_w = W;

	// The card lies as near as anything of the model can: its pixels only ever move away (SV_DepthGreaterEqual).
	const float4 nearest = float4(middle - normalize(Z.xyz) * radius, 1.0f);
	hpos = mul(m_WVP, float4(o.at, 1.0f));
	hpos.z = saturate(dot(Z, nearest) / max(dot(W, nearest), 1e-6f)) * hpos.w;
	return o;
}

#else // the pixel shaders

Texture2D	s_impostor_base;	// the colour, the share of the texel that is covered
Texture2D	s_impostor_form;	// the normal in the picture's frame, the height over the model's middle, the gloss

struct impostor_met
{
	float3	at;			// the model's space
	float3	normal;
	float4	base;
	float	gloss;
	int3	texel;		// of the nearest texel, z its level
};

// chance: two of the pixel's own, for the choice between the views round the eye's.
impostor_met	impostor_meet	(impostor_card I, float2 chance)
{
	// (The pixel's footprint first, ahead of any branch.)
	const float foot = max(length(ddx(I.at)), length(ddy(I.at)));
	const int numbered = int(I.middle.w + 0.5f);
	const bool shell = numbered >= DA_IMPOSTOR_PLACES;
	const int place = shell ? numbered - DA_IMPOSTOR_PLACES : numbered;
	const bool parallel_rays = I.eye.w < 0.5f;
	const float3 from = I.at - I.middle.xyz;
	const float3 ahead = parallel_rays ? I.eye.xyz : normalize(I.at - I.eye.xyz);

	float3 way, met;
	float raised = 0.0f;
	int2 cell;
	float side;
	[branch] if (shell)
	{
		// The face of the box the ray comes in by.
		const float3 turn = select(ahead < 0.0f, -1.0f, 1.0f);
		const float3 pace = turn / max(abs(ahead), 1e-6f);
		const float3 enters = (-turn * I.reach.xyz - from) * pace, leaves = (turn * I.reach.xyz - from) * pace;
		const float enter = max(enters.x, max(enters.y, enters.z));
		clip(min(leaves.x, min(leaves.y, leaves.z)) - enter);
		const int axis = enter == enters.x ? 0 : enter == enters.y ? 1 : 2;
		const int wall = axis * 2 + (turn[axis] > 0.0f ? 1 : 0);
		da_impostor_wall(wall, way.x, way.y, way.z);
		met = from + ahead * enter;
		raised = I.reach[axis];
		cell = int2(wall % DA_IMPOSTOR_WALL_COLUMNS, wall / DA_IMPOSTOR_WALL_COLUMNS);
		side = float(DA_IMPOSTOR_WALL);
	}
	else
	{
		// One of the four views round the eye's, each for its share of the pixels.
		const float3 back = parallel_rays ? -I.eye.xyz : I.eye.xyz - I.middle.xyz;
		float2 on;
		da_impostor_grid(back.x, back.y, back.z, on.x, on.y);
		cell = int2(floor(on + chance));
		da_impostor_wrap(cell.x, cell.y);
		da_impostor_way(cell.x, cell.y, way.x, way.y, way.z);
		met = from - ahead * (dot(from, way) / dot(ahead, way));
		side = float(DA_IMPOSTOR_VIEW);
	}
	float3 right;
	da_impostor_right(way.x, way.y, way.z, right.x, right.y, right.z);
	const float3 top = cross(right, way);

	// The samples stay inside the picture, a shell's inside its face, at the level they are read from.
	const float extent = I.reach.w;
	const float level = clamp(log2(max(foot * side / (2.0f * extent), 1e-4f)), 0.0f, float(DA_IMPOSTOR_LEVELS - 1));
	const float2 whole = shell ? float2(dot(abs(right), I.reach.xyz), dot(abs(top), I.reach.xyz)) / extent : float2(1.0f, 1.0f);
	const float2 bound = max(whole - exp2(ceil(level)) / side, 0.0f);
	const float2 corner = float2(da_impostor_column(place) * DA_IMPOSTOR_PLACE_W, da_impostor_row(place) * DA_IMPOSTOR_PLACE_H) +
		float2(cell) * side;

	// Where the ray crosses the flat picture, then where it crosses the surface as high as it stands there.
	const float2 flat_at = clamp(float2(dot(met, right), dot(met, top)) / extent, -bound, bound);
	const float2 flat_texel = corner + (flat_at * float2(0.5f, -0.5f) + 0.5f) * side;
	const float rough = (s_impostor_form.SampleLevel(smp_linear, flat_texel / float(DA_IMPOSTOR_SIDE), level).z * 2.0f - 1.0f) * extent;
	met += ahead * ((rough - raised) / min(dot(ahead, way), -0.2f));
	float2 at = float2(dot(met, right), dot(met, top)) / extent;
	clip(shell ? 1.0f : 1.0f - max(abs(at.x), abs(at.y)));
	at = clamp(at, -bound, bound);
	const float2 texel = corner + (at * float2(0.5f, -0.5f) + 0.5f) * side;

	impostor_met o;
	o.base = s_impostor_base.SampleLevel(smp_linear, texel / float(DA_IMPOSTOR_SIDE), level);
	const float4 form = s_impostor_form.SampleLevel(smp_linear, texel / float(DA_IMPOSTOR_SIDE), level);
	o.gloss = form.w;
	o.at = I.middle.xyz + (right * at.x + top * at.y + way * (form.z * 2.0f - 1.0f)) * extent;
	const float2 turned = form.xy * 2.0f - 1.0f;
	const float2 tilt = float2(turned.x + turned.y, turned.x - turned.y) * 0.5f;
	o.normal = normalize(right * tilt.x + top * tilt.y + way * max(1.0f - abs(tilt.x) - abs(tilt.y), 0.0f));
	const int nearest = int(level + 0.5f);
	o.texel = int3(int2(texel) >> nearest, nearest);
	return o;
}

float	impostor_depth	(impostor_card I, float3 at)
{
	return saturate(dot(I.depth_z, float4(at, 1.0f)) / max(dot(I.depth_w, float4(at, 1.0f)), 1e-6f));
}

#endif // DA_DRAW_RECORD_H

#endif // DA_IMPOSTOR_CARD_H
