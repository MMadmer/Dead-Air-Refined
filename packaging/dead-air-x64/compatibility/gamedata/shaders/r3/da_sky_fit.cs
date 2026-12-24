#pragma hlsl 2021
#include "da_sky_model.h"

// Where the sun stands in a picture of the sky and how strongly the picture follows the sky's model (da_sky_model.h).
//
// The upper half of the picture, as the dome shows it, is laid over the model turned to 48 sides under four heights of
// the sun, both as logarithms of their light: the best match is the side the picture was painted with, whatever the
// weather's config says of the sun. A match that explains less than two fifths of the picture is none: an even deck of
// clouds, or a sky with something else in it. How the picture's light goes with the model's under the sun it was painted
// for is a slope between logarithms, the power the model's change is taken to: the encoding of the colours and the
// painter's contrast are in it.

TextureCube s_sky0;
TextureCube s_sky1;
Texture3D s_sky_model;
sampler smp_rtlinear;
RWTexture2D<float4> u_sky_fit : register(u0);

uniform float4 da_sky_drawn;

static const uint ROWS = 12, SIDES = 48, COUNT = ROWS * SIDES;
static const uint LOOKS = 4; // into a cell of these, along each side of it
static const uint SUNS = 4, PLACES = SUNS * SIDES;
static const float SUN_LAYER[SUNS] = {0.146f, 0.515f, 0.651f, 0.798f}; // -5, 8, 22 and 45 degrees high
static const float SEEN = 0.64f;
static const float3 LIGHT = float3(0.2126f, 0.7152f, 0.0722f);
static const float TURN = 6.2831853f;

// The picture, the model under the four suns and under the one the picture was painted for.
groupshared float g_light[2 + SUNS][COUNT];
groupshared float g_spread[2 + SUNS];
groupshared float g_match[PLACES];

// The middle of a cell of the upper half of the sky: x round it, y up, both in cells.
float3 dir_of(float2 cell)
{
	const float y = (cell.y + 0.5f) / ROWS, side = cell.x / SIDES * TURN;
	const float flat_length = sqrt(1.0f - y * y);
	return float3(flat_length * sin(side), y, flat_length * cos(side));
}

// How the picture turned by so many cells and the model under a sun go together.
float together(uint sun, uint turn)
{
	float sum = 0.0f;
	[loop] for (uint i = 0; i < COUNT; ++i)
		sum += g_light[0][i / SIDES * SIDES + (i + turn) % SIDES] * g_light[1 + sun][i];
	return sum / COUNT;
}

[numthreads(PLACES, 1, 1)]
void main(uint3 group : SV_GroupID, uint index : SV_GroupIndex)
{
	const uint picture = group.x;
	const float painted = da_sky_drawn[picture];
	uint i;
	[loop] for (i = index; i < COUNT; i += PLACES)
	{
		const uint2 cell = uint2(i % SIDES, i / SIDES);
		float3 colour = 0.0f;
		[loop] for (uint look = 0; look < LOOKS * LOOKS; ++look)
		{
			const float3 at = da_sky_dome(dir_of(cell + (float2(look % LOOKS, look / LOOKS) + 0.5f) / LOOKS - 0.5f));
			colour += picture == 0 ? s_sky0.SampleLevel(smp_rtlinear, at, 0).rgb : s_sky1.SampleLevel(smp_rtlinear, at, 0).rgb;
		}
		g_light[0][i] = log(max(dot(colour, LIGHT) / (LOOKS * LOOKS), 0.004f));
		const float3 dir = dir_of(cell);
		[loop] for (uint sun = 0; sun <= SUNS; ++sun)
		{
			const float layer = sun < SUNS ? SUN_LAYER[sun] : max(painted, 0.0f);
			const float3 model = s_sky_model.SampleLevel(smp_rtlinear, da_sky_model_at(dir, float2(0.0f, 1.0f), layer), 0).rgb;
			g_light[1 + sun][i] = log(dot(model, LIGHT));
		}
	}
	GroupMemoryBarrierWithGroupSync();

	[branch] if (index < 2 + SUNS)
	{
		float mean = 0.0f, spread = 0.0f;
		[loop] for (i = 0; i < COUNT; ++i)
			mean += g_light[index][i];
		mean /= COUNT;
		[loop] for (i = 0; i < COUNT; ++i)
		{
			g_light[index][i] -= mean;
			spread += g_light[index][i] * g_light[index][i];
		}
		g_spread[index] = max(spread / COUNT, 1e-8f);
	}
	GroupMemoryBarrierWithGroupSync();

	g_match[index] = together(index / SIDES, index % SIDES) / sqrt(g_spread[0] * g_spread[1 + index / SIDES]);
	GroupMemoryBarrierWithGroupSync();

	[branch] if (index == 0)
	{
		uint best = 0;
		[loop] for (i = 1; i < PLACES; ++i)
			best = g_match[i] > g_match[best] ? i : best;
		float4 fit = 0.0f;
		[branch] if (painted >= 0.0f && g_match[best] > SEEN)
		{
			// Between the sides, where the parabola through the best and its two neighbours is highest.
			const uint row = best / SIDES * SIDES, turn = best % SIDES;
			const float before = g_match[row + (turn + SIDES - 1) % SIDES], after = g_match[row + (turn + 1) % SIDES];
			const float bend = before - 2.0f * g_match[best] + after;
			const float side = (turn + (bend < -1e-6f ? 0.5f * (before - after) / bend : 0.0f)) / SIDES * TURN;
			fit = float4(sin(side), cos(side), clamp(together(SUNS, turn) / g_spread[1 + SUNS], 0.0f, 0.45f), 1.0f);
		}
		u_sky_fit[uint2(picture, 0)] = fit;
	}
}
