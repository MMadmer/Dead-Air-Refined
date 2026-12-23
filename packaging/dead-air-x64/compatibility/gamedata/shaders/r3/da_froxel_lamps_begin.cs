#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The lamps' light in the air (da_froxel.h), before the frame's lamps are added to it: the previous frame's, reprojected,
// times the share of it that is kept, and in w the share of the frame's own samples. A froxel without a history takes them
// whole; one in the reach of a lamp that moved, turned or changed keeps less of what the lamp was. Where the shadows are
// rays (rt/rt_air_lamps.hlsl) every other froxel is sampled a frame, in turn: the rest keep their history whole, w = 0.

#include "common.h"
#define DA_FROXEL_NO_SAMPLE
#include "da_froxel.h"
#include "da_light_grid.h"

Texture3D s_froxel_lamps_hist;
RWTexture3D<float4> u_froxel_lamps : register(u0);

uniform float4x4 m_froxel_v2w;		// view -> world
uniform float4x4 m_froxel_reproj;	// view -> the previous frame's clip space (unjittered)
// x: the history's share kept (0: no history), y: the share kept by a lamp that changed, z: 1 where one did, w: 0 where every
// froxel is sampled, else 1 or 2, the frame's turn.
uniform float4 da_froxel_keep;

bool da_froxel_lamp_changed(float3 Pw)
{
	DaLightWalk walk = da_light_walk(da_grid_cell(Pw, da_light_grid_inner, da_light_grid_outer));
	uint i;
	[loop] while (da_light_next(walk, i))
	{
		const DaGridLight L = s_da_lights[i];
		const float3 d = Pw - L.pos.xyz;
		[branch] if ((L.info.x & DA_LIGHT_CHANGED) != 0u && dot(d, d) * L.pos.w < 1.0f)
			return true;
	}
	return false;
}

[numthreads(4, 4, 4)]
void main(uint3 id : SV_DispatchThreadID)
{
	[branch] if (any(id >= uint3(da_froxel_grid.xyz)))
		return;

	float4 air = float4(0.0f, 0.0f, 0.0f, 1.0f);
	[branch] if (da_froxel_keep.x > 0.0f)
	{
		const float2 uv = (float2(id.xy) + 0.5f) / da_froxel_grid.xy;
		const float4 Pv = float4(da_froxel_view(uv, da_froxel_depth(float(id.z) + 0.5f)), 1.0f);
		const float4 prev = mul(m_froxel_reproj, Pv);
		[branch] if (prev.w > da_froxel_range.x)
		{
			const float3 tc = float3(prev.xy / prev.w * float2(0.5f, -0.5f) + 0.5f, da_froxel_slice(prev.w) / da_froxel_grid.z);
			[branch] if (all(tc == saturate(tc)))
			{
				const bool rests = da_froxel_keep.w > 0.0f && ((id.x + id.y + id.z + uint(da_froxel_keep.w)) & 1u) != 0u;
				float keep = rests ? 1.0f : da_froxel_keep.x;
				[branch] if (da_froxel_keep.z > 0.0f)
					keep = da_froxel_lamp_changed(mul(m_froxel_v2w, Pv).xyz) ? da_froxel_keep.y : keep;
				air = float4(s_froxel_lamps_hist.SampleLevel(smp_rtlinear, tc, 0).rgb * keep, 1.0f - keep);
			}
		}
	}
	u_froxel_lamps[id] = air;
}
