#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The cloth through the middles of the cells of a flat grid (EffectVolumes.cpp): vertices as a level has them, four for each
// quad. A thread makes the vertex of a cell and puts it into the four quads round it.
#include "common.h"

ByteAddressBuffer records : register(t0);	// sheet_cells of xrEffects/Play/Show.cpp
RWByteAddressBuffer vertices : register(u0);

uniform float4 da_sheet;		// x: where the records begin, in sixteen words, y: the bricks along x, zw: the cells
uniform float4 da_sheet_to;		// x: the first quad, y: how much of it is shown

#define SHEET_VERTEX	32u

struct Cell
{
	float3 position;
	float4 color;
	float2 uv, open;
	bool is_there;
};

Cell cell_at(int2 at)
{
	Cell made = (Cell)0;
	if (any(at < 0) || any(at >= int2(da_sheet.zw)))
		return made;
	const uint2 a = uint2(at);
	const uint page = (a.x >> 3) + (a.y >> 3) * uint(da_sheet.y), from = uint(da_sheet.x) * 64u + (page * 64u + (a.x & 7u) + (a.y & 7u) * 8u) * 32u;
	const uint4 one = records.Load4(from), two = records.Load4(from + 16u);
	made.position = asfloat(one.xyz);
	made.uv = float2(f16tof32(one.w), f16tof32(one.w >> 16));
	made.color = float4(f16tof32(two.x), f16tof32(two.x >> 16), f16tof32(two.y), f16tof32(two.y >> 16));
	made.open = float2(f16tof32(two.z), f16tof32(two.z >> 16));
	made.is_there = made.color.a > 0.0f;
	return made;
}

// As D3DCOLOR has them.
uint color_of(float4 c)
{
	const uint4 b = uint4(saturate(c) * 255.0f + 0.5f);
	return b.z | b.y << 8 | b.x << 16 | b.w << 24;
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
	const int2 at = int2(id.xy), size = int2(da_sheet.zw);
	if (any(at >= size))
		return;
	Cell round[9];
	for (int i = 0; i < 9; ++i)
		round[i] = cell_at(at + int2(i % 3 - 1, i / 3 - 1));
	const Cell own = round[4];
	const float3 left = round[3].is_there ? round[3].position : own.position, right = round[5].is_there ? round[5].position : own.position;
	const float3 before = round[1].is_there ? round[1].position : own.position, behind = round[7].is_there ? round[7].position : own.position;
	const float3 along = right - left, across = behind - before;
	const float3 N = normalize(cross(across, along) + float3(0.0f, 1e-9f, 0.0f));
	const float3 T = normalize(along - N * dot(along, N) + float3(1e-9f, 0.0f, 0.0f)), B = cross(N, T);
	// A coordinate has sixteen bits for 32 tiles, and eight more for what is between two of its steps.
	const float2 whole = clamp(own.uv, -31.0f, 31.0f) * 1024.0f, low = floor(whole);
	const int2 uv = int2(low);
	const float2 rest = whole - low;
	const uint4 one = uint4(asuint(own.position), color_of(float4(N * 0.5f + 0.5f, own.open.x)));
	const uint4 two = uint4(color_of(float4(T * 0.5f + 0.5f, rest.x)), color_of(float4(B * 0.5f + 0.5f, rest.y)), color_of(float4(own.color.rgb, own.open.y)),
		uint(uv.x) & 0xffffu | uint(uv.y) << 16);
	for (int q = 0; q < 4; ++q)
	{
		// The quad that begins `to` this one, where it is the corner opposite.
		const int2 corner = int2(q & 1, q >> 1), begin = at - corner;
		if (any(begin < 0) || any(begin >= size - 1))
			continue;
		const int first = (1 - corner.y) * 3 + 1 - corner.x;
		const bool whole_quad = round[first].is_there && round[first + 1].is_there && round[first + 3].is_there && round[first + 4].is_there;
		const uint number = uint(da_sheet_to.x) + uint(begin.x + begin.y * (size.x - 1));
		// The order of the corners is that of the renderer's index buffer: 0 2 3, 0 3 1 of a quad's vertices.
		const uint to = (number * 4u + uint(corner.x + corner.y * 2)) * SHEET_VERTEX;
		vertices.Store4(to, whole_quad ? one : 0u);
		vertices.Store4(to + 16u, whole_quad ? two : 0u);
	}
}
