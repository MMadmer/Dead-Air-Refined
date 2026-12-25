#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The sample points of the passes that average over frames: ray directions, points of a light, steps of a march
// (docs/dead-air/render-features/raytracing.md, "Sampling"; tools/qa/render/ray_sequence.py measures them).
//
// A pixel walks the R2 sequence (Roberts 2018), a third number the golden ratio's, one step a RAY it traces: the index is
// visit * rays + ray, and a visit is a frame that traces the pixel - every frame, or every fourth where a pass takes the
// four pixels of a 2x2 block in turn (frame >> 2). Stepped by anything else the sequence loses what it is for: four R2
// steps move the first number by 0.0195 alone.
// Neighbours start apart: the first number by interleaved gradient noise (Jimenez 2014), the second by the R2 lattice over
// the pixels, so any few pixels together cover the square and a small spatial filter finds the mean.
// The fractions are 32-bit integers: exact at any frame, and the wrap of the counter is the wrap of the sequence.

#ifndef DA_SAMPLING_H
#define DA_SAMPLING_H

// 1 / g and 1 / g^2 of the plastic number, 1 / the golden ratio, times 2^32.
#define DA_R2_X		3242174889u
#define DA_R2_Y		2447445414u
#define DA_GOLDEN	2654435769u

float da_ign(float2 pixel)
{
	return frac(52.9829189f * frac(dot(pixel, float2(0.06711056f, 0.00583715f))));
}

float da_unorm(uint v)
{
	return float(v >> 8) * (1.0f / 16777216.0f);
}

// The uses that are no traced pass's of the G-buffer (the others are RT_STREAM_ of rt/rt_common.hlsli, 0 to 6 and 9): the lamps
// in the air, a froxel's point and the lamp it draws.
#define DA_STREAM_AIR		7u
#define DA_STREAM_AIR_LAMP	8u

// Two numbers in [0, 1) for ray `ray` of the `rays` a pixel traces in its visit `visit`. `stream` tells the uses of one
// pixel apart.
float2 da_sample2(uint2 pixel, uint visit, uint ray, uint rays, uint stream)
{
	const uint2 p = pixel + stream * uint2(23u, 41u);
	const uint index = visit * rays + ray;
	return float2(frac(da_ign(float2(p)) + da_unorm(index * DA_R2_X)),
		da_unorm(p.x * DA_R2_X + p.y * DA_R2_Y + index * DA_R2_Y));
}

// A third number for the same ray: even together with the two above.
float da_sample1(uint2 pixel, uint visit, uint ray, uint rays, uint stream)
{
	const uint2 p = pixel.yx + stream * uint2(41u, 23u) + 17u;
	return frac(da_ign(float2(p)) + da_unorm((visit * rays + ray) * DA_GOLDEN));
}

// A reservoir of one: whether the entry of weight `w` takes the place, `total` being the sum of the weights with it. u in
// [0, 1) is rescaled and serves the next entry. A division on the card may round: the first entry is taken whatever its
// share comes to, or a u at the top of its range would leave the reservoir empty.
bool da_reservoir_take(float w, float total, inout float u)
{
	const float share = w / total;
	const bool take = w == total || u < share;
	u = min(take ? u / share : (u - share) / (1.0f - share), 0.99999994f);
	return take;
}

#endif // DA_SAMPLING_H
