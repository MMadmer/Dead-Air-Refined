#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The shadow of a volume goes into the map of da_smoke_shadow.h: one ray along the light for each texel its box covers. What
// the volumes before it have left there and what it adds become one layer (SmokeShade.h joins them the same way).
#include "common.h"
#include "da_effect_volume.h"

Texture3D<float> s_dense : register(t0);
RWTexture2D<float4> u_map : register(u0);

uniform float4 da_shade_rect;	// the first texel and how many
uniform float4 da_shade_corner;	// the corner of the map in the world, where the way along the light begins
uniform float4 da_shade_right;	// a texel in the world
uniform float4 da_shade_up;
uniform float4 da_shade_along;	// the way of the light

// Two layers become the even one that has the depth, the middle and the spread of both.
float3 joined(float3 a, float3 b)
{
	const float depth = a.x + b.x;
	const float2 share = float2(a.x, b.x) / depth, middles = float2(a.y + a.z, b.y + b.z) * 0.5f, widths = float2(a.z - a.y, b.z - b.y);
	const float middle = dot(share, middles);
	const float2 off = middles - middle;
	const float reach = sqrt(3.0f * dot(share, widths * widths / 12.0f + off * off));
	return float3(depth, max(middle - reach, min(a.y, b.y)), min(middle + reach, max(a.z, b.z)));
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
	if (any(id.xy >= uint2(da_shade_rect.zw)))
		return;
	const uint2 at = uint2(da_shade_rect.xy) + id.xy;
	const float2 texel = float2(at) + 0.5f;
	const float3 from = da_volume_to_cells(da_shade_corner.xyz + da_shade_right.xyz * texel.x + da_shade_up.xyz * texel.y);
	const float3 along = da_volume_way_to_cells(da_shade_along.xyz);
	const float3 inverse = 1.0f / select(abs(along) < 1e-6f, 1e-6f, along);
	const float3 a = -from * inverse, b = (da_volume_cells - from) * inverse;
	const float3 in_at = min(a, b), out_at = max(a, b);
	const float begin = max(in_at.x, max(in_at.y, in_at.z)), way = min(out_at.x, min(out_at.y, out_at.z)) - begin;
	if (way <= 0.0f)
		return;

	// A texel of what is read is two cells wide.
	const uint steps = uint(clamp(ceil(way * length(along) * 0.5f), 1.0f, 96.0f));
	const float stride = way / float(steps);
	float sum = 0.0f, first = 0.0f, second = 0.0f;
	for (uint i = 0u; i < steps; ++i)
	{
		const float t = (float(i) + 0.5f) * stride;
		const float3 cell = from + along * (begin + t);
		const float dense = s_dense.SampleLevel(smp_rtlinear, da_volume_uvw(cell, 2.0f), 0) * da_volume_face(cell);
		sum += dense;
		first += dense * t;
		second += dense * t * t;
	}
	const float depth = min(sum * stride * da_volume_corner.w, 16.0f);
	if (depth < 1e-3f)
		return;
	const float middle = first / sum, reach = sqrt(max(3.0f * (second / sum - middle * middle), 0.0f)) + 0.5f * stride;
	float3 layer = float3(depth, begin + max(middle - reach, 0.0f), begin + min(middle + reach, way));
	const float3 before = u_map[at].xyz;
	if (before.x > 0.0f)
		layer = joined(float3(before.x, before.yz / before.x), layer);
	u_map[at] = float4(layer.x, layer.yz * layer.x, 0.0f);
}
