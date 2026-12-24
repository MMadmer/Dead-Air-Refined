#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The depth pyramid of the G-buffer stage in one dispatch (da_hzb.cpp), read from the depth attachment itself.
// Each group reduces a tile of 128 x 128 pixels to its texels of levels 0-6 (64 x 64 down to 1); the last group to finish
// reduces the level 6 texels of all of them to the remaining levels. A texel of level k is the farthest depth of the
// pixels [x 2^(k+1), (x + 1) 2^(k+1)) inside the depth; the reads past the depth's edge are clamped to it, so a texel past
// a level's edge repeats pixels of the texel that covers them and a maximum is unchanged.
// With DA_HZB_RANGE (da_hzb_range.cs) a texel holds the nearest depth too, without the first-person hands.

#ifdef DA_HZB_RANGE
#define DA_HZB_VALUE float2		// x the nearest depth, y the farthest
#define DA_HZB_NONE float2(1.0f, 0.0f)
#include "shared\frame_constants.h"

static const float4 da_hud_light2 = da_frame.da_hud_light2;	// x the depth the first-person slice ends at (da_first_person.h)
float2	taken	(float d)				{ return d < da_hud_light2.x ? DA_HZB_NONE : d.xx; }
float2	joined	(float2 a, float2 b)	{ return float2(min(a.x, b.x), max(a.y, b.y)); }
#else
#define DA_HZB_VALUE float
#define DA_HZB_NONE 0.0f
float	taken	(float d)				{ return d; }
float	joined	(float a, float b)		{ return max(a, b); }
#endif

Texture2D<float>				s_depth_src;
// Coherent: the last group reads the level 6 texels the other groups wrote.
globallycoherent RWTexture2D<DA_HZB_VALUE>	da_hzb_rw		: register(u0);
// The groups finished, back to zero when the last one is done.
RWTexture2D<uint>				da_hzb_count	: register(u1);

uniform float4	da_hzb_spd;			// x the pyramid's levels, y the groups, zw the depth's size (pixels)
uniform float4	da_hzb_spd_lv[14];	// each level: xy its first texel, zw its size

groupshared DA_HZB_VALUE	gs_d[16][16];
groupshared uint	gs_last;

void	store	(uint k, int2 t, DA_HZB_VALUE d)
{
	if (k < uint(da_hzb_spd.x) && all(t < int2(da_hzb_spd_lv[k].zw)))
		da_hzb_rw[int2(da_hzb_spd_lv[k].xy) + t] = d;
}

// The 2 x 2 texels of level k - 1 under texel t of level k (the last row and column clamped).
DA_HZB_VALUE	reduce	(uint k, int2 t)
{
	const int2 base = int2(da_hzb_spd_lv[k - 1].xy), last = int2(da_hzb_spd_lv[k - 1].zw) - 1;
	DA_HZB_VALUE d = DA_HZB_NONE;
	[unroll] for (int y = 0; y < 2; ++y)
		[unroll] for (int x = 0; x < 2; ++x)
			d = joined(d, da_hzb_rw[base + min(t * 2 + int2(x, y), last)]);
	return d;
}

[numthreads(256, 1, 1)]
void	main	(uint3 gid : SV_GroupID, uint gi : SV_GroupIndex)
{
	const int2 last = int2(da_hzb_spd.zw) - 1;
	// This thread's 4 x 4 texels of level 0, 2 x 2 of level 1, one of level 2.
	const int2 t2 = int2(gi % 16u, gi / 16u);
	const int2 t0 = int2(gid.xy) * 64 + t2 * 4;
	DA_HZB_VALUE l2 = DA_HZB_NONE;
	[unroll] for (int by = 0; by < 2; ++by)
	{
		[unroll] for (int bx = 0; bx < 2; ++bx)
		{
			DA_HZB_VALUE l1 = DA_HZB_NONE;
			[unroll] for (int y = 0; y < 2; ++y)
			{
				[unroll] for (int x = 0; x < 2; ++x)
				{
					const int2 t = t0 + int2(bx * 2 + x, by * 2 + y);
					const int2 s0 = t * 2;
					DA_HZB_VALUE d = DA_HZB_NONE;
					[unroll] for (int sy = 0; sy < 2; ++sy)
						[unroll] for (int sx = 0; sx < 2; ++sx)
							d = joined(d, taken(s_depth_src.Load(int3(min(s0 + int2(sx, sy), last), 0))));
					store(0u, t, d);
					l1 = joined(l1, d);
				}
			}
			store(1u, int2(gid.xy) * 32 + t2 * 2 + int2(bx, by), l1);
			l2 = joined(l2, l1);
		}
	}
	store(2u, int2(gid.xy) * 16 + t2, l2);
	gs_d[t2.y][t2.x] = l2;
	GroupMemoryBarrierWithGroupSync();
	// Levels 3-6 in the group's memory: 8 x 8, 4 x 4, 2 x 2, 1.
	uint size = 8u;
	[unroll] for (uint k = 3u; k <= 6u; ++k)
	{
		const bool on = gi < size * size;
		const int2 t = int2(gi % size, gi / size);
		DA_HZB_VALUE d = DA_HZB_NONE;
		if (on)
			d = joined(joined(gs_d[t.y * 2][t.x * 2], gs_d[t.y * 2][t.x * 2 + 1]), joined(gs_d[t.y * 2 + 1][t.x * 2], gs_d[t.y * 2 + 1][t.x * 2 + 1]));
		GroupMemoryBarrierWithGroupSync();
		if (on)
		{
			gs_d[t.y][t.x] = d;
			store(k, int2(gid.xy) * int(size) + t, d);
		}
		GroupMemoryBarrierWithGroupSync();
		size >>= 1u;
	}
	// The last group to finish takes the rest from level 6.
	if (gi == 0u)
	{
		DeviceMemoryBarrier();
		uint before;
		InterlockedAdd(da_hzb_count[uint2(0u, 0u)], 1u, before);
		gs_last = before + 1u == uint(da_hzb_spd.y) ? 1u : 0u;
	}
	GroupMemoryBarrierWithGroupSync();
	if (gs_last == 0u)
		return;
	DeviceMemoryBarrierWithGroupSync();
	const uint levels = uint(da_hzb_spd.x);
	for (uint k = 7u; k < levels; ++k)
	{
		const uint w = uint(da_hzb_spd_lv[k].z), n = w * uint(da_hzb_spd_lv[k].w);
		for (uint i = gi; i < n; i += 256u)
		{
			const int2 t = int2(i % w, i / w);
			da_hzb_rw[int2(da_hzb_spd_lv[k].xy) + t] = reduce(k, t);
		}
		DeviceMemoryBarrierWithGroupSync();
	}
	if (gi == 0u)
		da_hzb_count[uint2(0u, 0u)] = 0u;
}
