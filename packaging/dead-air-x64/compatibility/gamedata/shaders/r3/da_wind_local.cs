#pragma hlsl 2021
#include "da_wind_core.h"
#include "da_wind_source.h"

// One frame of what the local sources of wind do round the camera: the plants' answer (da_wind_local.h), in every cell a
// damped spring that the sources push, and the air itself (da_wind_air.h), which has no memory. A group is one brick of a
// volume, the bricks a source reaches or that have not come to rest yet. The spring is that of a blade of grass - nine
// radians a second, a third of the swing left after three tenths of one -, so what a front lays down comes back past
// upright once and settles.

ByteAddressBuffer da_wl_data : register(t0);	// the sources, the bricks, the bricks' lists of sources (da_wl_layout)
Texture3D<float4> da_wl_was0 : register(t1);	// the volumes a frame back: the lean's XZ and its speed
Texture3D<float4> da_wl_was1 : register(t2);
RWTexture3D<float4> u_wind0 : register(u0);
RWTexture3D<float4> u_wind1 : register(u1);
RWTexture3D<float4> u_wind_air : register(u2);

uniform float4 da_wl_spring;	// the step's matrix: the lean from the lean and the speed, the speed from both
uniform float4 da_wl_layout;	// x: where the bricks start in the data, y: where the lists do, z: 1 / the step's length

#define DA_WL_AIR 2u
static const float3 da_wl_cell[3] = { float3(0.5f, 2.0f, 0.5f), float3(2.0f, 4.0f, 2.0f), float3(1.0f, 2.0f, 1.0f) };

// erf by a hyperbolic tangent, within a thousandth or two.
float da_wl_erf(float x) { return tanh(x * (1.1284f + 0.1009f * x * x)); }

// A front pushes a cell for as long as it passes: its push over the step, however long that is, so that the spring takes
// the same from it at any frame rate, and its first swing reaches the front's strength.
float da_wl_front(da_wind_src S, float dist)
{
	const float w = S.size;
	const float slow = 9.0f * w / (2.0f * DA_WS_BLAST_SPEED);
	return 0.0826f * exp(slow * slow) * da_wl_layout.z *
		(da_wl_erf((S.to - dist) / w) - da_wl_erf((S.from - dist) / w));
}

da_wind_src da_wl_source(uint item)
{
	const uint row = da_wl_data.Load(uint(da_wl_layout.y) + item * 4u);
	return da_wl_data.Load<da_wind_src>(row * 48u);
}

[numthreads(8, 4, 8)]
void main(uint3 group : SV_GroupID, uint3 local : SV_GroupThreadID)
{
	// x: the brick's place, X and Z in bricks (16 bits each, signed); y: its Y, bits 16 and 17: the volume, bit 18: nothing
	// of it was there a frame back, bit 19: at rest, only wiped; z: its first source in the lists, w: their number.
	const uint4 brick = da_wl_data.Load4(uint(da_wl_layout.x) + group.x * 16u);
	const uint level = (brick.y >> 16) & 3u;
	const bool rests = (brick.y & (1u << 19)) != 0u;
	const int3 at = int3(int(brick.x << 16) >> 16, int(brick.y << 16) >> 16, int(brick.x) >> 16) * int3(8, 4, 8) + int3(local);
	const uint3 texel = uint3(at & int3(127, level == DA_WL_AIR ? 31 : 15, 127));
	const float3 pos = (float3(at) + 0.5f) * da_wl_cell[level];

	// (The same for the engine: env::WindField::PushAt.)
	[branch] if (level == DA_WL_AIR)
	{
		float3 air = float3(0.0f, 0.0f, 0.0f);
		[branch] if (!rests)
			[loop] for (uint i = 0u; i < brick.w; ++i)
			{
				const da_wind_src S = da_wl_source(brick.z + i);
				const da_wind_push push = da_wind_source_push(S, pos.x, pos.y, pos.z);
				const float when = S.shape < 0.5f ? da_ws_blast_air(distance(pos, float3(S.px, S.py, S.pz)), S.to, S.size) : 1.0f;
				air += float3(push.x, push.y, push.z) * when;
			}
		u_wind_air[texel] = float4(air * DA_WS_SPEED, 0.0f);
		return;
	}

	float4 state = float4(0.0f, 0.0f, 0.0f, 0.0f);
	[branch] if (!rests)
	{
		float2 force = float2(0.0f, 0.0f);
		[loop] for (uint i = 0u; i < brick.w; ++i)
		{
			const da_wind_src S = da_wl_source(brick.z + i);
			const da_wind_push push = da_wind_source_push(S, pos.x, pos.y, pos.z);
			const float when = S.shape < 0.5f ? da_wl_front(S, distance(pos, float3(S.px, S.py, S.pz))) : 1.0f;
			force += float2(push.x, push.z) * when;
		}
		[branch] if ((brick.y & (1u << 18)) == 0u)
			state = level ? da_wl_was1[texel] : da_wl_was0[texel];
		// The spring's own motion about the push, exact for a push held over the step.
		const float2 away = state.xy - force;
		state = float4(force + away * da_wl_spring.x + state.zw * da_wl_spring.y, away * da_wl_spring.z + state.zw * da_wl_spring.w);
	}
	[branch] if (level)
		u_wind1[texel] = state;
	else
		u_wind0[texel] = state;
}
