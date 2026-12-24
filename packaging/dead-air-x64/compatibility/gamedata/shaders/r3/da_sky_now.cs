#pragma hlsl 2021

// The sky of the moment as one cube: the weather's two pictures mixed, each under the sun of the moment
// (da_sky_relight.h), as the dome shows them (sky2.ps). The haze, the reflections, the water and the rays read it for both
// of the pictures the stock shaders take. Six mips of it come at once, each the mean of the one before.

TextureCube s_sky0;
TextureCube s_sky1;
sampler smp_rtlinear;
#include "da_sky_relight.h"

RWTexture2DArray<float3> u_sky0 : register(u0);
RWTexture2DArray<float3> u_sky1 : register(u1);
RWTexture2DArray<float3> u_sky2 : register(u2);
RWTexture2DArray<float3> u_sky3 : register(u3);
RWTexture2DArray<float3> u_sky4 : register(u4);
RWTexture2DArray<float3> u_sky5 : register(u5);

// x: texels a side; y: 1 for the picture the dome shows, 0 for the small copy, which is read by the direction itself;
// z: the first of the faces made.
uniform float4 da_sky_cube;

static const uint SIDE = 32;

groupshared float3 g_sky[SIDE][SIDE];

float3 face_dir(uint face, float2 at)
{
	switch (face)
	{
	case 0: return float3(1.0f, -at.y, -at.x);
	case 1: return float3(-1.0f, -at.y, at.x);
	case 2: return float3(at.x, 1.0f, at.y);
	case 3: return float3(at.x, -1.0f, -at.y);
	case 4: return float3(at.x, -at.y, 1.0f);
	default: return float3(-at.x, -at.y, -1.0f);
	}
}

float3 half_of(uint2 at, uint reach)
{
	return 0.25f * (g_sky[at.y][at.x] + g_sky[at.y][at.x + reach] + g_sky[at.y + reach][at.x] + g_sky[at.y + reach][at.x + reach]);
}

[numthreads(SIDE, SIDE, 1)]
void main(uint3 thread : SV_DispatchThreadID, uint3 in_group : SV_GroupThreadID)
{
	const uint3 id = uint3(thread.xy, thread.z + uint(da_sky_cube.z));
	const float3 dir = normalize(face_dir(id.z, (float2(id.xy) + 0.5f) * (2.0f / da_sky_cube.x) - 1.0f));
	float3 light0, light1;
	const float3 at0 = da_sky_picture(0, dir, light0), at1 = da_sky_picture(1, dir, light1);
	const bool dome = da_sky_cube.y > 0.5f;
	const float3 sky = lerp(s_sky0.SampleLevel(smp_rtlinear, dome ? da_sky_dome(at0) : at0, 0).rgb * light0,
		s_sky1.SampleLevel(smp_rtlinear, dome ? da_sky_dome(at1) : at1, 0).rgb * light1, da_sky_sun.w);
	const uint2 at = in_group.xy;
	g_sky[at.y][at.x] = sky;
	u_sky0[id] = sky;

#define DA_SKY_MIP(level)                                                                                              \
	GroupMemoryBarrierWithGroupSync();                                                                                 \
	[branch] if (all((at & ((1u << level) - 1u)) == 0u))                                                               \
	{                                                                                                                  \
		const float3 mean = half_of(at, 1u << (level - 1));                                                            \
		g_sky[at.y][at.x] = mean;                                                                                      \
		u_sky##level[uint3(id.xy >> level, id.z)] = mean;                                                              \
	}
	DA_SKY_MIP(1)
	DA_SKY_MIP(2)
	DA_SKY_MIP(3)
	DA_SKY_MIP(4)
	DA_SKY_MIP(5)
#undef DA_SKY_MIP
}
