#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The lamps of one shadow atlas batch in the air (da_froxel.h; docs/dead-air/VOLUMETRIC_LIGHT.md, section 4), while their
// maps are in the atlas: what each lights a froxel with - its reach, cone, projector or torch beam and shadow -, times the
// lamp's own strength in the air, into the lamps' volume. The volumes' records are read (da_light_volumes.h). A group first
// takes the records that reach the sphere about its froxels, a bit each: none is left out however many there are, and
// their light is summed in their order.

#include "common.h"
#define DA_FROXEL_NO_SAMPLE
#include "da_froxel.h"
#include "da_air_lamp.h"
#include "da_light_falloff.h"
#include "da_torch_beam.h"
#include "da_sampling.h"
#include "da_lv_lamp.h"

Texture2D s_smap;	// the batch's atlas
SamplerComparisonState smp_smap;
RWTexture3D<float4> u_froxel_lamps : register(u0);

uniform float4 da_froxel_batch;	// x: the batch's first record, y: its records, z: the frame, w: unused
uniform float4 da_froxel_box;	// xyz: the first froxel of the box the batch's lamps reach, a group's corner

#define DA_AIR_GROUP		4u
#define DA_AIR_WORDS		64u		// the bits of a frame's records (da_light_volumes.cpp kMaxLights), a word a thread
groupshared uint gs_lamps[DA_AIR_WORDS];

// Whether a lamp may light a point of the sphere.
bool da_air_touches(uint a, float3 centre, float radius)
{
	const float4 air = asfloat(DA_LOAD4(da_lv_lights, a + DA_LV_AIR_OFFSET));
	[branch] if (air.x <= 0.0f)
		return false;
	const float3 d = centre - asfloat(DA_LOAD4(da_lv_lights, a)).xyz;
	const float d2 = dot(d, d);
	const float reach = rsqrt(air.y) + radius;
	[branch] if (d2 >= reach * reach)
		return false;
	const uint info = DA_LOAD4(da_lv_lights, a + 48u).x;
	[branch] if ((info & 15u) == DA_LV_FACE)
	{
		// The four planes about a cube face stand at 45 degrees to its axis.
		const uint face = info >> 4, axis = face >> 1;
		const float3 w = float3(dot(d, da_lv_axes[0].xyz), dot(d, da_lv_axes[1].xyz), dot(d, da_lv_axes[2].xyz));
		const float3 b = abs(w);
		const float ahead = (face & 1u) != 0u ? -w[axis] : w[axis];
		const float across = axis == 0u ? max(b.y, b.z) : axis == 1u ? max(b.x, b.z) : max(b.x, b.y);
		return across - ahead <= radius * 1.4142136f;
	}
	[branch] if ((info & 15u) != DA_LV_SPOT)
		return true;
	const float4 dir = asfloat(DA_LOAD4(da_lv_lights, a + 32u));
	const float along = dot(d, dir.xyz);
	const float aside = sqrt(max(d2 - along * along, 0.0f));
	return along >= -radius && aside * dir.w - along * sqrt(max(1.0f - dir.w * dir.w, 0.0f)) <= radius;
}

// What a lamp scatters toward the eye per metre of view depth, the mean over the slice.
float3 da_air_lamp(uint a, float3 v, float2 slice, float u)
{
	const float4 air = asfloat(DA_LOAD4(da_lv_lights, a + DA_LV_AIR_OFFSET));
	const float3 lamp = asfloat(DA_LOAD4(da_lv_lights, a)).xyz;
	const float4 dir = asfloat(DA_LOAD4(da_lv_lights, a + 32u));
	const uint4 info = DA_LOAD4(da_lv_lights, a + 48u);
	const uint type = info.x & 15u;
	float2 t = slice;
	[branch] if (!da_air_reach(v, lamp, air.y, t))
		return 0.0f;
	[branch] if (type == DA_LV_SPOT && !da_air_cone(v, lamp, dir.xyz, dir.w, t))
		return 0.0f;
	const float3 P = v * lerp(t.x, t.y, u);
	const float3 d = P - lamp;
	[branch] if (type == DA_LV_FACE && da_lv_face(d) != (info.x >> 4))
		return 0.0f;
	const float d2 = dot(d, d);
	float3 lit = da_light_att(d2 * air.y) * (t.y - t.x) / (slice.y - slice.x);

	const bool projector = (info.y & (DA_LV_LMAP_XFORM | DA_LV_LMAP_SHADOW)) != 0u;
	[branch] if ((info.y & DA_LV_SHADOW) != 0u || projector)
	{
		const float4 P4 = float4(P, 1.0f);
		const float4 PS = float4(dot(asfloat(DA_LOAD4(da_lv_lights, a + 64u)), P4), dot(asfloat(DA_LOAD4(da_lv_lights, a + 80u)), P4),
			dot(asfloat(DA_LOAD4(da_lv_lights, a + 96u)), P4), dot(asfloat(DA_LOAD4(da_lv_lights, a + 112u)), P4));
		[branch] if ((info.y & DA_LV_SHADOW) != 0u)
			lit *= s_smap.SampleCmpLevelZero(smp_smap, PS.xy / PS.w, PS.z / PS.w).x;
		[branch] if (projector)
		{
			float2 uv = PS.xy;
			[flatten] if ((info.y & DA_LV_LMAP_XFORM) != 0u)
				uv = float2(dot(asfloat(DA_LOAD4(da_lv_lights, a + 128u)), P4), dot(asfloat(DA_LOAD4(da_lv_lights, a + 144u)), P4));
			// A froxel is no finer than a sixteenth of the projector's picture.
			lit *= da_lv_projector(info.w, uv / PS.w, float2(1.0f / 16.0f, 0.0f), float2(0.0f, 1.0f / 16.0f)).rgb;
		}
	}
	[branch] if ((info.y & DA_LV_BEAM) != 0u)
		lit *= da_torch_beam((info.y & DA_LV_BEAM_WIDE) != 0u, d2, dot(d, dir.xyz), dir.w);
	return asfloat(DA_LOAD4(da_lv_lights, a + 16u)).rgb * lit * air.x;
}

[numthreads(DA_AIR_GROUP, DA_AIR_GROUP, DA_AIR_GROUP)]
void main(uint3 group : SV_GroupID, uint3 local : SV_GroupThreadID, uint index : SV_GroupIndex)
{
	const uint3 corner = uint3(da_froxel_box.xyz) + group * DA_AIR_GROUP;
	gs_lamps[index] = 0u;
	GroupMemoryBarrierWithGroupSync();

	const float2 uv0 = float2(corner.xy) / da_froxel_grid.xy, uv1 = float2(corner.xy + DA_AIR_GROUP) / da_froxel_grid.xy;
	const float z0 = da_froxel_depth(float(corner.z)), z1 = da_froxel_depth(float(corner.z + DA_AIR_GROUP));
	const float3 centre = da_froxel_view(0.5f * (uv0 + uv1), 0.5f * (z0 + z1));
	float radius2 = 0.0f;
	[unroll] for (uint k = 0u; k < 8u; ++k)
	{
		const float2 uv = float2((k & 1u) != 0u ? uv1.x : uv0.x, (k & 2u) != 0u ? uv1.y : uv0.y);
		const float3 e = da_froxel_view(uv, (k & 4u) != 0u ? z1 : z0) - centre;
		radius2 = max(radius2, dot(e, e));
	}
	const uint first = uint(da_froxel_batch.x), count = uint(da_froxel_batch.y);
	[loop] for (uint i = index; i < count; i += DA_AIR_GROUP * DA_AIR_GROUP * DA_AIR_GROUP)
	{
		[branch] if (da_air_touches((first + i) * DA_LV_STRIDE, centre, sqrt(radius2)))
			InterlockedOr(gs_lamps[i >> 5], 1u << (i & 31u));
	}
	GroupMemoryBarrierWithGroupSync();

	const uint3 id = corner + local;
	[branch] if (any(id >= uint3(da_froxel_grid.xyz)))
		return;
	const uint2 pixel = id.xy + id.z * uint2(5u, 3u);
	const uint frame = uint(da_froxel_batch.z);
	const float2 uv = (float2(id.xy) + da_sample2(pixel, frame, 0u, 1u, DA_STREAM_AIR)) / da_froxel_grid.xy;
	const float u = da_sample1(pixel, frame, 0u, 1u, DA_STREAM_AIR);
	const float3 v = da_froxel_view(uv, 1.0f);
	const float2 slice = float2(da_froxel_depth(float(id.z)), da_froxel_depth(float(id.z + 1u)));
	float3 sum = 0.0f;
	[loop] for (uint n = 0u; n < (count + 31u) >> 5; ++n)
	{
		[loop] for (uint bits = gs_lamps[n]; bits != 0u; bits &= bits - 1u)
			sum += da_air_lamp((first + (n << 5) + firstbitlow(bits)) * DA_LV_STRIDE, v, slice, u);
	}
	[branch] if (any(sum > 0.0f))
	{
		const float4 air = u_froxel_lamps[id];
		u_froxel_lamps[id] = float4(air.rgb + sum * air.w, air.w);
	}
}
