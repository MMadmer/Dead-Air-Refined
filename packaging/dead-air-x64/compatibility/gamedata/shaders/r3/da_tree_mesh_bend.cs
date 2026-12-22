#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The bushes' bends of the frame (da_tree_mesh_bend.h): one lane an axis, a group a run of up to 64 axes of one bush.
// An axis's record is its own turn under the wind and the motors and the turns of the axes it hangs from, composed
// from the root out; the nearest bushes' a frame back too, for their motion vectors.

#define DA_WM_BODY_PRESS
#include "common.h"
#include "da_shrub_common.h"
#include "da_tree_mesh_bend.h"

RWByteAddressBuffer	da_plant_bend_out	: register(u0);
ByteAddressBuffer	da_plant_jobs		: register(t7);	// 16 bytes a job: the bush's record, its first axis, the count, unused
uniform float4		da_plant_jobs0;		// x the first job, y the jobs, z groups a row

shrub_axis	plant_axis	(uint index)
{
	const uint4 a = da_shrub_axes.Load4(index * PLANT_AXIS_REC), b = da_shrub_axes.Load4(index * PLANT_AXIS_REC + 16u);
	const float2 lf = shrub_h2(b.y);
	shrub_axis X = (shrub_axis)0;
	X.base = asfloat(a.xyz);
	X.parent = a.w & 0xFFFFu;
	X.attach = float(a.w >> 16) * (1.0f / 65535.0f);
	X.dir = shrub_oct(b.x);
	X.len = lf.x;
	X.flex = lf.y;
	X.freq = f16tof32(b.z & 0xFFFFu);
	X.phase = float(b.z >> 16) * (1.0f / 65536.0f);
	X.level = b.w & 0xFFu;
	return X;
}

void	plant_bend_write	(uint r, uint axis, shrub_inst I, float detail, bool prev)
{
	const shrub_wind W = shrub_wind_at(I, prev);
	const shrub_axis X0 = plant_axis(I.axis0 + axis);
	// The axes it hangs from, the nearest first, and where on each.
	uint up[PLANT_LEVELS] = (uint[PLANT_LEVELS])0;
	float at[PLANT_LEVELS] = (float[PLANT_LEVELS])0;
	uint n = 0u, a = X0.parent;
	float share = X0.attach;
	[loop] while (n < PLANT_LEVELS && a != PLANT_NO_AXIS)
	{
		up[n] = a;
		at[n] = share;
		++n;
		const uint w = da_shrub_axes.Load((I.axis0 + a) * PLANT_AXIS_REC + 12u);
		a = w & 0xFFFFu;
		share = float(w >> 16) * (1.0f / 65535.0f);
	}
	// From the root out: an axis may turn by what the axes before it left of the chain's limit, its own record and the
	// records of all that hangs from it by the same angle.
	float4 Q = float4(0.0f, 0.0f, 0.0f, 1.0f);
	float3 T = float3(0.0f, 0.0f, 0.0f);
	float left = SHRUB_CHAIN_TURN;
	[loop] for (; n > 0u; --n)
	{
		const shrub_axis X = plant_axis(I.axis0 + up[n - 1u]);
		float3 base, k;
		float A;
		shrub_axis_turn_of(X, I, W, base, k, A);
		const float turn = min(A * saturate(detail - float(X.level)), left) * sqrt(at[n - 1u]);
		[branch] if (turn > 0.0f)
		{
			left -= turn;
			float sn, cs;
			sincos(0.5f * turn, sn, cs);
			const float4 R = float4(k * sn, cs);
			T += shrub_qrot(Q, base - shrub_qrot(R, base));
			Q = shrub_qmul(Q, R);
		}
	}
	float3 base0, k0;
	float A0;
	shrub_axis_turn_of(X0, I, W, base0, k0, A0);
	A0 = min(A0 * saturate(detail - float(X0.level)), left);
	const uint b = r * PLANT_BEND_REC;
	da_plant_bend_out.Store4(b, asuint(Q));
	da_plant_bend_out.Store4(b + 16u, uint4(asuint(T), shrub_oct_pack(k0)));
	da_plant_bend_out.Store4(b + 32u, uint4(asuint(base0), asuint(A0)));
}

[numthreads(64, 1, 1)]
void	main	(uint3 gid : SV_GroupID, uint3 tid : SV_GroupThreadID)
{
	const uint g = gid.y * uint(da_plant_jobs0.z) + gid.x;
	if (g >= uint(da_plant_jobs0.y))
		return;
	const uint4 J = da_plant_jobs.Load4((uint(da_plant_jobs0.x) + g) * 16u);
	if (tid.x >= J.z)
		return;
	const shrub_inst I = shrub_inst_load(J.x);
	const float detail = asfloat(da_shrub_inst.Load(J.x * SHRUB_INST_REC + 104u));
	const uint axis = J.y + tid.x, r = I.axis_bend + axis;
	plant_bend_write(r, axis, I, detail, false);
	[branch] if (da_shrub_time.z > 0.5f && r < uint(da_plant_bend.y))
		plant_bend_write(uint(da_plant_bend.x) + r, axis, I, detail, true);
}
