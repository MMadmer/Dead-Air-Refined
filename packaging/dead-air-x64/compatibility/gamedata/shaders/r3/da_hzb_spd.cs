#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The depth pyramid of the G-buffer stage in one dispatch (da_hzb.cpp, the Vulkan renderer's): the same
// texture and the same values as da_hzb.cs level by level, read from the depth attachment itself instead of its copy.
// Each group reduces a tile of 128 x 128 pixels to its texels of levels 0-6 (64 x 64 down to 1); the last group to finish
// reduces the level 6 texels of all of them to the remaining levels. A texel of level k is the farthest depth of the
// pixels [x 2^(k+1), (x + 1) 2^(k+1)) inside the depth; the reads past the depth's edge are clamped to it, as da_hzb.cs
// clamps them, so a texel past a level's edge repeats pixels of the texel that covers them and a maximum is unchanged.

Texture2D<float>				s_depth_src;
// Coherent: the last group reads the level 6 texels the other groups wrote.
globallycoherent RWTexture2D<float>	da_hzb_rw		: register(u0);
// The groups finished, back to zero when the last one is done.
RWTexture2D<uint>				da_hzb_count	: register(u1);

uniform float4	da_hzb_spd;			// x the pyramid's levels, y the groups, zw the depth's size (pixels)
uniform float4	da_hzb_spd_lv[14];	// each level: xy its first texel, zw its size

groupshared float	gs_d[16][16];
groupshared uint	gs_last;

void	store	(uint k, int2 t, float d)
{
	if (k < uint(da_hzb_spd.x) && all(t < int2(da_hzb_spd_lv[k].zw)))
		da_hzb_rw[int2(da_hzb_spd_lv[k].xy) + t] = d;
}

// The farthest of the 2 x 2 texels of level k - 1 under texel t of level k (the last row and column clamped).
float	reduce	(uint k, int2 t)
{
	const int2 base = int2(da_hzb_spd_lv[k - 1].xy), last = int2(da_hzb_spd_lv[k - 1].zw) - 1;
	float d = 0.0f;
	[unroll] for (int y = 0; y < 2; ++y)
		[unroll] for (int x = 0; x < 2; ++x)
			d = max(d, da_hzb_rw[base + min(t * 2 + int2(x, y), last)]);
	return d;
}

[numthreads(256, 1, 1)]
void	main	(uint3 gid : SV_GroupID, uint gi : SV_GroupIndex)
{
	const int2 last = int2(da_hzb_spd.zw) - 1;
	// This thread's 4 x 4 texels of level 0, 2 x 2 of level 1, one of level 2.
	const int2 t2 = int2(gi % 16u, gi / 16u);
	const int2 t0 = int2(gid.xy) * 64 + t2 * 4;
	float l2 = 0.0f;
	[unroll] for (int by = 0; by < 2; ++by)
	{
		[unroll] for (int bx = 0; bx < 2; ++bx)
		{
			float l1 = 0.0f;
			[unroll] for (int y = 0; y < 2; ++y)
			{
				[unroll] for (int x = 0; x < 2; ++x)
				{
					const int2 t = t0 + int2(bx * 2 + x, by * 2 + y);
					const int2 s0 = t * 2;
					float d = 0.0f;
					[unroll] for (int sy = 0; sy < 2; ++sy)
						[unroll] for (int sx = 0; sx < 2; ++sx)
							d = max(d, s_depth_src.Load(int3(min(s0 + int2(sx, sy), last), 0)));
					store(0u, t, d);
					l1 = max(l1, d);
				}
			}
			store(1u, int2(gid.xy) * 32 + t2 * 2 + int2(bx, by), l1);
			l2 = max(l2, l1);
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
		float d = 0.0f;
		if (on)
			d = max(max(gs_d[t.y * 2][t.x * 2], gs_d[t.y * 2][t.x * 2 + 1]), max(gs_d[t.y * 2 + 1][t.x * 2], gs_d[t.y * 2 + 1][t.x * 2 + 1]));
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
