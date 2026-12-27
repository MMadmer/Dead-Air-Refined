#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The haze of the frame as a volume over the view (da_haze.cpp; docs/dead-air/WEATHER.md, "The haze"), read by
// da_haze_at of da_fog_common.h. How much of it there is, the weather's fog says, with the layer over the ground and the
// rain (da_fog_height, da_fog_ceiling). Its colour goes with that amount: the full haze is the sky behind it, as the
// weather's tint and sky share make it (da_fog_mix_sky), and the thin one is the air near the eye, which the whole sky
// about the horizon lights and the sun, sent on by drops and molecules.
//
// While the rain has gaps (env/RainField.h) every column goes along its way under the clouds and gathers what falls there:
// a shower that is far off stands as a grey curtain under its cloud, over the land in the volume and over the sky in a
// picture of its own (da_clouds.ps).

TextureCube s_sky0;
Texture2D s_tonemap;
Texture2D<float> s_da_rain_map; // the share of the sky with less cloud than a place has
sampler smp_rtlinear;
#include "da_fog_common.h"
#include "da_rain_field.h"
#include "da_sky_air.h"
#include "da_tone.h"

RWTexture3D<float4> u_haze : register(u0);
RWTexture2D<float4> u_curtain : register(u1);

uniform float4x4 m_haze_v2w; // view -> world
// rgb: the light of the sun on the air; w: how far the thin haze is the lit air's, 0 where nothing is known of the sun.
uniform float4 da_haze_sun;
// Of the rain with gaps. xy: the corner of its map in the world; z: 1 / the map's side; w: what the heaviest rain takes
// from the light in a metre.
uniform float4 da_rain_map_at;
uniform float4 da_rain_law; // da_rain_share's `dry` and `top`; how far the clouds say where it falls; the rain of the country
// x: the rain at the eye; y: what else hangs in the air takes in a metre; zw: the way of a storm over its reach.
uniform float4 da_rain_eye;
uniform float4 da_rain_storm[5]; // the rain along that way, 17 places

static const uint GROUP = 8;
static const uint RING = 16; // directions about the horizon
static const uint STEPS = 24; // on the way through the rain, the longer the farther
static const float RAIN_REACH = 4000.0f;
static const float CURTAIN = 0.6f; // the most a shower hides of the clouds behind it

groupshared float3 g_ring_sky[RING];
groupshared float3 g_ring_sun[RING];

static float g_way[STEPS + 1]; // the metres of the column's steps from the eye
static float g_depth[STEPS + 1]; // the optical depth of the rain up to there

// The colour the haze takes in a direction where it is full.
float3 haze_full(float3 dir)
{
	const float3 to_sky = da_fog_sky_dir(dir, 0.0f);
	return da_fog_mix_sky(da_frame.fog_color.rgb, s_sky0.SampleLevel(smp_rtlinear, to_sky, da_fog.y).rgb, to_sky);
}

// The sun's light the air sends to the eye, in the scale of a white surface: a medium that sends it all ways alike sends
// a quarter of what the surface does.
float3 haze_sun(float3 dir)
{
	const float cos_t = dot(dir, -da_sun_dir.xyz);
	const DaAir air = da_air_at(0.0f);
	const float3 phase = (air.molecules * da_air_molecules_phase(cos_t) + air.haze * da_air_haze_phase(cos_t)) /
		(air.molecules + air.haze);
	return da_haze_sun.rgb * (DA_AIR_PI * phase);
}

// What falls at a place, from the eye in xz: env::RainFrame::At.
float rain_at(float2 from_eye)
{
	const float2 at = da_frame.eye_position.xz + from_eye;
	const float share = s_da_rain_map.SampleLevel(smp_rtlinear, (at - da_rain_map_at.xy) * da_rain_map_at.z, 0.0f);
	const float shower = lerp(da_rain_law.w, da_rain_share(share, da_rain_law.x, da_rain_law.y), da_rain_law.z);
	const float along = saturate(dot(from_eye, da_rain_eye.zw) * 0.5f + 0.5f) * 16.0f;
	const uint i = min(uint(along), 15u);
	const float storm = lerp(da_rain_storm[i / 4][i % 4], da_rain_storm[(i + 1) / 4][(i + 1) % 4], along - float(i));
	return max(shower, storm);
}

void gather_rain(float3 dir)
{
	// Nothing falls above the clouds.
	const float rise = max(da_frame.da_cloud_params.y - da_frame.eye_position.y, 100.0f);
	const float ends = dir.y * RAIN_REACH > rise ? rise / dir.y : RAIN_REACH;
	float before = rain_at(0.0f);
	g_way[0] = 0.0f;
	g_depth[0] = 0.0f;
	[loop] for (uint i = 1; i <= STEPS; ++i)
	{
		const float part = float(i) / STEPS;
		g_way[i] = min(part * part * RAIN_REACH, ends);
		const float rain = rain_at(dir.xz * g_way[i]);
		g_depth[i] = g_depth[i - 1] + 0.5f * (before + rain) * da_rain_map_at.w * (g_way[i] - g_way[i - 1]);
		before = rain;
	}
}

float rain_depth(float dist)
{
	const float at = min(dist, g_way[STEPS]);
	const uint i = min(uint(sqrt(at / RAIN_REACH) * STEPS), STEPS - 1);
	const float between = saturate((at - g_way[i]) / max(g_way[i + 1] - g_way[i], 1e-3f));
	return lerp(g_depth[i], g_depth[i + 1], between) + dist * da_rain_eye.y;
}

[numthreads(GROUP, GROUP, 1)]
void main(uint3 id : SV_DispatchThreadID, uint index : SV_GroupIndex)
{
	const float2 pixel = float2(id.xy) / (DA_HAZE_SIZE.xy - 1.0f) * da_frame.pos_decompression_params2.xy;
	const float2 ray = pixel * da_frame.pos_decompression_params.zw - da_frame.pos_decompression_params.xy;
	const float3 dir = normalize(mul(m_haze_v2w, float4(ray, 1.0f, 0.0f)).xyz);
	const float exposure = s_tonemap.Load(int3(0, 0, 0)).x;
	float3 full = haze_full(dir);

	// What falls out there beyond what falls here hides the sky behind it: water in the shade of its own cloud, with
	// little of the sky's colour.
	const bool gaps = da_frame.da_rain_gaps.x > 0.0f;
	[branch] if (gaps)
	{
		gather_rain(dir);
		const float beyond = max(g_depth[STEPS] - g_way[STEPS] * da_rain_eye.x * da_rain_map_at.w, 0.0f);
		const float hidden = CURTAIN * (1.0f - exp(-beyond));
		const float3 grey = lerp(full, dot(full, float3(0.2126f, 0.7152f, 0.0722f)).xxx, 0.6f) * 0.72f;
		full = lerp(full, grey, hidden);
		u_curtain[id.xy] = float4(min(grey * exposure, DA_SCENE_PEAK) * hidden, hidden);
	}

	const float model = da_haze_sun.w * saturate(da_fog.x);
	if (index < RING)
	{
		float2 around;
		sincos(2.0f * DA_AIR_PI * float(index) / RING, around.x, around.y);
		const float3 out_there = float3(around.x, 0.0f, around.y);
		g_ring_sky[index] = haze_full(out_there);
		g_ring_sun[index] = haze_sun(out_there);
	}
	GroupMemoryBarrierWithGroupSync();

	float3 thin = full;
	[branch] if (model > 0.0f)
	{
		float3 sky = 0.0f, mean = 0.0f;
		[unroll] for (uint i = 0; i < RING; ++i)
		{
			sky += g_ring_sky[i] / RING;
			mean += g_ring_sun[i] / RING;
		}
		// The sun moves the mean light of the horizon, the author's, no further than to a half and to twice of it.
		const float3 sun = haze_sun(dir);
		const float3 lit = sky * exp2((sun - mean) / max(2.0f * sky + sun + mean, 1e-4f));
		thin = lerp(full, lit, model);
	}

	const float3 eye = da_frame.eye_position;
	const uint slices = uint(DA_HAZE_SIZE.z);
	[loop] for (uint slice = 0; slice < slices; ++slice)
	{
		const float s = float(slice) / float(slices - 1);
		const float dist = s * s * da_frame.fog_params.z;
		const float ramp = saturate(dist * da_frame.fog_params.w + da_frame.fog_params.x);
		float fog;
		[branch] if (gaps)
			fog = da_fog_rain_depth(ramp, rain_depth(dist));
		else
			fog = da_fog_rain(ramp, dist);
		const float hides = da_fog_ceiling(da_fog_layer(fog, eye + dir * dist, eye, dist));
		const float3 light = min(lerp(thin, full, hides) * exposure, DA_SCENE_PEAK);
		u_haze[uint3(id.xy, slice)] = float4(light * hides, hides);
	}
}
