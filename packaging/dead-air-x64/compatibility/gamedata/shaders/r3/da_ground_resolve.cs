#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The near ground window's products from its raster (da_ground.cpp), one 16 x 16 tile per group:
//   Htop     the topmost non-passable surface (world y)
//   Hg       Htop opened with a 3 x 3 square (erode, then dilate): posts, rails, wires and thin props drop
//            out, so the snow passes under them and they stick out of it. Under a water surface Hg is that
//            surface: the snow grid crosses frozen water on it, and the shore is no step
//   base     the surface the ground's snow lies on: Hg, except where Hg is a cover, something standing over the
//            ground - a roof, a wall, a vehicle, a block. Whether one stands there the bake knows (its covers,
//            dilated by a texel); where it knows of none, Hg is the ground, whatever its height. A cover's base
//            is the ground beside it, as far as that reaches in, then the bake's ground under it, or its own
//            floor level with those: the ground's snow runs on under the eaves and up to a wall's foot at the
//            height of the ground one sees there, never up a roof (the snow shells lie on top of those,
//            da_snow_shell.vs)
//   shelter  how much of the sky's snow such a cover keeps off the ground under it, from the share of the
//            5 x 5 texels round it under a cover: 1 deep under a roof (no snow on its floor, not along its
//            walls either), a part under an eave or the edge of a vehicle (the wind blows some under), none a
//            texel out from the footprint: a soft drip line, no moat
//   taper    0 on a cliff texel (a jump of the base or no surface), 1 at half a metre from the nearest
//            one: the snow grid thins to nothing at a bank instead of hanging a curtain, over water as over
//            land. A cover's footprint is no cliff. Under a water surface the texel stores -1 - taper (the
//            snow skips the lake bed under it)
//   shore    the continuous quantities of the waterline: the opened solid surface under the water too (the
//            bed), the highest water surface within DA_GR_AP texels and how far inside that reach the texel
//            lies (1 up to half of it, 0 at its end). The snow passes cut a frozen pond's sheet where the
//            bilinear ground crosses that level (da_sn_shore), not along the water texels' squares.
// The water is what the game draws as water (env/DrawnWater.h), a pond's or a puddle's on a roof.
// Texels outside the window are read as "nothing here": the toroidal map holds another place there.

Texture2D<uint> s_gr_solid;
Texture2D<uint> s_gr_water;
Texture2D<uint> s_gr_low;
// The level's ground at 1 m (da_snow.cpp, R16_UNORM: y = da_gr_lvl.x + v * da_gr_lvl.y, 0 = none).
Texture2D<float> s_gr_ground;
// The highest node of the level's AI in each of those texels, the same encoding (0 = none).
Texture2D<float> s_gr_walk;
// The bake's covers at 1 m (da_snow.cpp, dilated by a texel): 1 an overhang (only those shelter the ground under
// them), 0.5 a solid object, 0 none.
Texture2D<float> s_gr_overhang;
#include "da_voxel_ground.h"

RWTexture2D<float> u_top : register(u0);
RWTexture2D<float4> u_base : register(u1);
RWTexture2D<float4> u_shore : register(u2);

uniform float4 da_gr_rect;  // world texels x0, z0, x1, z1 (exclusive) to write
uniform float4 da_gr_win;   // x texel (m), y texels per metre, z texels per side, w taper radius (texels, 1..2)
uniform float4 da_gr_valid; // world texels x0, z0, x1, z1 (exclusive) the window holds
uniform float4 da_gr_level; // the bake's textures: texel = xz * xy + zw (texel centres at +0.5)
uniform float4 da_gr_lvl;   // x lowest y, y range (m), zw unused

#define DA_GR_NONE (-10000.0)
#define DA_GR_T 16
// The apron, and the reach of the water level (da_ground.cpp k_apron: a raster change reaches this far).
#define DA_GR_AP 8
#define DA_GR_S0 (DA_GR_T + 2 * DA_GR_AP)
#define DA_GR_S1 (DA_GR_S0 - 2)
#define DA_GR_S2 (DA_GR_S1 - 2)
#define DA_GR_S3 (DA_GR_S2 - 4)
#define DA_GR_S4 (DA_GR_S3 - 2)
// A water surface this far above the opened solid surface makes the texel a water texel.
#define DA_GR_WET 0.05
// Water no deeper than this over a cover stands on it.
#define DA_GR_PUDDLE 0.25
// A cover: this far over the ground (da_snow_field.h, da_snow_cover_over). A floor so far under it is another surface.
#define DA_GR_OVER 0.35
// Two heights of the ground this far apart within a metre are a street and a roof, no slope.
#define DA_GR_STOREY 2.5
// The kinds of cover: an overhang shelters the ground under it, a solid object only takes the ground's snow under it,
// hidden; a deck the level's AI walks is none, but no ground beside a cover either.
#define DA_GR_OVERHANG 1.0
#define DA_GR_SOLID 0.5
#define DA_GR_DECK 0.1
// Over it: a cover.
#define DA_GR_COVER 0.25

groupshared float gs_top[DA_GR_S0 * DA_GR_S0];
groupshared float gs_wat[DA_GR_S0 * DA_GR_S0];
groupshared float gs_ero[DA_GR_S1 * DA_GR_S1];
groupshared float gs_hg[DA_GR_S2 * DA_GR_S2];
// The base without the ground beside: Hg, or the bake's ground under a cover.
groupshared float gs_under[DA_GR_S2 * DA_GR_S2];
groupshared float gs_cover[DA_GR_S2 * DA_GR_S2];
groupshared float gs_base[DA_GR_S3 * DA_GR_S3];
groupshared float gs_cliff[DA_GR_S4 * DA_GR_S4];
// The water level along each row over the output columns: the highest surface within DA_GR_AP texels, and
// DA_GR_AP minus the distance to the nearest water texel in that row (-1: none).
groupshared float gs_lvl_row[DA_GR_S0 * DA_GR_T];
groupshared float gs_near_row[DA_GR_S0 * DA_GR_T];

float da_ground_unord(uint u)
{
	const float f = asfloat((u & 0x80000000u) ? (u & 0x7FFFFFFFu) : ~u);
	return (u == 0u) ? DA_GR_NONE : f;
}

bool da_gr_inside(int2 t)
{
	return t.x >= int(da_gr_valid.x) && t.y >= int(da_gr_valid.y) && t.x < int(da_gr_valid.z) && t.y < int(da_gr_valid.w);
}

// World texel modulo the window size; every world texel of a level is above -256 n.
int2 da_gr_addr(int2 t)
{
	const int n = int(da_gr_win.z);
	return int2(uint2(t + n * 256) % uint(n));
}

// The surface the snow sees at an opened texel: the water surface where one lies above the opened solid.
float da_gr_surface(float hg, float water)
{
	return (water > DA_GR_NONE * 0.5 && water > hg + DA_GR_WET) ? water : hg;
}

// The level's ground at a window texel, bilinear (DA_GR_NONE: none there). `dug`: a voxel terrain says it itself, as it is
// now: the bake does not know what was dug since.
float da_gr_ground(int2 t, out bool dug)
{
	float vy;
	float2 vs;
	dug = voxel_ground((float2(t) + 0.5) * da_gr_win.x, vy, vs);
	[branch] if (dug)
		return vy;
	const float2 xz = (float2(t) + 0.5) * da_gr_win.x;
	const float2 p = xz * da_gr_level.xy + da_gr_level.zw - 0.5;
	const float2 i = floor(p);
	const float2 f = p - i;
	const int2 q = int2(i);
	const float a = s_gr_ground.Load(int3(q, 0)), b = s_gr_ground.Load(int3(q + int2(1, 0), 0));
	const float c = s_gr_ground.Load(int3(q + int2(0, 1), 0)), d = s_gr_ground.Load(int3(q + int2(1, 1), 0));
	[branch] if (min(min(a, b), min(c, d)) <= 0.0)
		return DA_GR_NONE;
	// (Of a street and a roof the street: in between, the ground of a house's walls climbed them.)
	const float lo = min(min(a, b), min(c, d)), hi = max(max(a, b), max(c, d));
	return da_gr_lvl.x + (((hi - lo) * da_gr_lvl.y > DA_GR_STOREY) ? lo : lerp(lerp(a, b, f.x), lerp(c, d, f.x), f.y)) * da_gr_lvl.y;
}

// Does the level's AI walk on a surface at about y round a window texel (its own 1 m texel and the eight round it:
// a deck's nodes stop short of its edge), a node over its metre's ground (da_snow_walkable, da_snow_deck_node)?
bool da_gr_walked(int2 t, float y)
{
	const int2 q = int2(floor(((float2(t) + 0.5) * da_gr_win.x) * da_gr_level.xy + da_gr_level.zw));
	bool walked = false;
	[unroll] for (int j = -1; j <= 1; ++j)
		[unroll] for (int i = -1; i <= 1; ++i)
		{
			const float v = s_gr_walk.Load(int3(q + int2(i, j), 0));
			const float w = da_gr_lvl.x + v * da_gr_lvl.y;
			const float gv = s_gr_ground.Load(int3(q + int2(i, j), 0));
			const float g = da_gr_lvl.x + gv * da_gr_lvl.y;
			walked = walked || (v > 0.0 && w > y - 0.25 && w < y + 0.3 && (gv <= 0.0 || w > g + 0.25));
		}
	return walked;
}

// The bake's kind of cover over a window texel: 1 an overhang (a roof, an eave), 0.5 a solid object (a block, a car, a
// stump), 0 none.
float da_gr_bake_cover(int2 t)
{
	const int2 q = int2(floor(((float2(t) + 0.5) * da_gr_win.x) * da_gr_level.xy + da_gr_level.zw));
	return s_gr_overhang.Load(int3(q, 0));
}

// The lowest surface facing up at a window texel (DA_GR_NONE: none).
float da_gr_low(int2 t)
{
	const uint v = da_gr_inside(t) ? s_gr_low.Load(int3(da_gr_addr(t), 0)) : 0u;
	return (v == 0u) ? DA_GR_NONE : da_ground_unord(~v);
}

[numthreads(DA_GR_T, DA_GR_T, 1)]
void main(uint3 gid : SV_GroupID, uint3 tid : SV_GroupThreadID, uint gi : SV_GroupIndex)
{
	const int2 out0 = int2(da_gr_rect.xy) + int2(gid.xy) * DA_GR_T;
	const int2 org = out0 - DA_GR_AP;

	[loop] for (uint k = gi; k < uint(DA_GR_S0 * DA_GR_S0); k += DA_GR_T * DA_GR_T)
	{
		const int2 t = org + int2(k % DA_GR_S0, k / DA_GR_S0);
		const bool inside = da_gr_inside(t);
		gs_top[k] = inside ? da_ground_unord(s_gr_solid.Load(int3(da_gr_addr(t), 0))) : DA_GR_NONE;
		gs_wat[k] = inside ? da_ground_unord(s_gr_water.Load(int3(da_gr_addr(t), 0))) : DA_GR_NONE;
	}
	GroupMemoryBarrierWithGroupSync();

	// erosion: the lowest of the 3 x 3
	[loop] for (uint k1 = gi; k1 < uint(DA_GR_S1 * DA_GR_S1); k1 += DA_GR_T * DA_GR_T)
	{
		const int2 c = int2(k1 % DA_GR_S1, k1 / DA_GR_S1) + 1;
		float m = gs_top[c.y * DA_GR_S0 + c.x];
		[unroll] for (int j = -1; j <= 1; ++j)
			[unroll] for (int i = -1; i <= 1; ++i)
				m = min(m, gs_top[(c.y + j) * DA_GR_S0 + c.x + i]);
		gs_ero[k1] = m;
	}
	// the water level along the rows (separable square window: rows here, columns at the output)
	[loop] for (uint kr = gi; kr < uint(DA_GR_S0 * DA_GR_T); kr += DA_GR_T * DA_GR_T)
	{
		const int row = int(kr / DA_GR_T);
		const int col = int(kr % DA_GR_T) + DA_GR_AP;
		float lvl = DA_GR_NONE;
		float near = -1.0;
		[loop] for (int i = -DA_GR_AP; i <= DA_GR_AP; ++i)
		{
			const float w = gs_wat[row * DA_GR_S0 + col + i];
			[flatten] if (w > DA_GR_NONE * 0.5)
			{
				lvl = max(lvl, w);
				near = max(near, float(DA_GR_AP - abs(i)));
			}
		}
		gs_lvl_row[kr] = lvl;
		gs_near_row[kr] = near;
	}
	GroupMemoryBarrierWithGroupSync();

	// dilation: the highest eroded of the 3 x 3; the covers and the ground under them; elsewhere the water surface
	// over it
	[loop] for (uint k2 = gi; k2 < uint(DA_GR_S2 * DA_GR_S2); k2 += DA_GR_T * DA_GR_T)
	{
		const int2 c = int2(k2 % DA_GR_S2, k2 / DA_GR_S2) + 1;
		float m = DA_GR_NONE;
		[unroll] for (int j = -1; j <= 1; ++j)
			[unroll] for (int i = -1; i <= 1; ++i)
				m = max(m, gs_ero[(c.y + j) * DA_GR_S1 + c.x + i]);
		const int2 t = org + c + 1;
		const float water = gs_wat[(c.y + 1) * DA_GR_S0 + c.x + 1];
		float cover = 0.0;
		float ground = DA_GR_NONE;
		// (What lies deeper under water than a puddle is a pond's bed, a wreck or a stone on it: the pond is the surface.)
		[branch] if (m > DA_GR_NONE * 0.5 && water < m + DA_GR_PUDDLE)
		{
			const float bake = da_gr_bake_cover(t);
			bool known = bake > DA_GR_COVER;
			// A voxel terrain may have been dug from under a thing the bake took for ground: there the height over it says so,
			// with a floor between or a metre's difference.
			[branch] if (known || da_vx_place.w > 0.0)
			{
				bool dug;
				ground = da_gr_ground(t, dug);
				const float over = (ground > DA_GR_NONE * 0.5) ? m - ground : 0.0;
				[branch] if (dug && !known && over > DA_GR_OVER)
				{
					const float low = da_gr_low(t);
					known = over > 1.0 || (low > DA_GR_NONE * 0.5 && m - low > DA_GR_OVER);
				}
				// The bake's kind is a metre wide and dilated by one: only a cover standing an overhang's clearance (1.5 m,
				// da_snow_bake.cpp) over the ground takes it - crates a metre from a house's eave took the eave's and stood in a
				// bare patch.
				[branch] if (known && over > DA_GR_OVER)
					cover = da_gr_walked(t, m) ? DA_GR_DECK : (bake > 0.75 && over > 1.5) ? DA_GR_OVERHANG : DA_GR_SOLID;
			}
		}
		// The water on a cover is held by it, no pond the ground lies in: the texel stays the cover's.
		const bool covered = cover > DA_GR_COVER;
		const float hg = covered ? m : da_gr_surface(m, water);
		gs_hg[k2] = hg;
		gs_cover[k2] = cover;
		gs_under[k2] = covered ? ground : hg;
	}
	GroupMemoryBarrierWithGroupSync();

	// The base. A cover's texels within two of its edge take the height of the ground nearest to them: the bake's is a
	// metre wide, and a wall's own texels, which reach out from its foot, let the base sink under the visible ground there
	// in teeth. A roof beside them is no ground of theirs.
	[loop] for (uint kb = gi; kb < uint(DA_GR_S3 * DA_GR_S3); kb += DA_GR_T * DA_GR_T)
	{
		const int2 c = int2(kb % DA_GR_S3, kb / DA_GR_S3) + 2;
		const int ci = c.y * DA_GR_S2 + c.x;
		float base = gs_under[ci];
		[branch] if (gs_cover[ci] > DA_GR_COVER)
		{
			float nearest = 1e6, sum = 0.0, count = 0.0;
			[loop] for (int j = -2; j <= 2; ++j)
				[loop] for (int i = -2; i <= 2; ++i)
				{
					const int cn = ci + j * DA_GR_S2 + i;
					const float y = gs_under[cn];
					const float d = float(i * i + j * j);
					[branch] if (gs_cover[cn] <= 0.0 && y > DA_GR_NONE * 0.5 && y < gs_under[ci] + DA_GR_STOREY && d <= nearest)
					{
						const float keep = (d < nearest) ? 0.0 : 1.0;
						sum = sum * keep + y;
						count = count * keep + 1.0;
						nearest = d;
					}
				}
			base = (count > 0.0) ? sum / count : base;
			// Its own floor where that is level with it, exact under an eave and a bridge's arch. Not a house's raised floor (the
			// snow climbed into the doorway in white teeth) nor a cellar's or a sunken crate's bottom (a moat along the walls).
			const float low = da_gr_low(org + c + 2);
			[branch] if (low > DA_GR_NONE * 0.5 && gs_hg[ci] - low > DA_GR_OVER)
				base = clamp(low, base - 0.05, base + 0.1);
		}
		gs_base[kb] = base;
	}
	GroupMemoryBarrierWithGroupSync();

	// cliffs: no surface, or a step to a neighbour above what a 50 degree slope gives over one texel; never
	// into a cover's footprint (the ground runs on under it: the snow outside goes up to the wall whole) unless
	// the texel stands well over the cover's base - a walked bridge deck over the ground: the grid hung from it in curtains
	const float jump = max(0.35, 1.2 * da_gr_win.x);
	[loop] for (uint k3 = gi; k3 < uint(DA_GR_S4 * DA_GR_S4); k3 += DA_GR_T * DA_GR_T)
	{
		const int2 c = int2(k3 % DA_GR_S4, k3 / DA_GR_S4) + 1;
		const int ci = c.y * DA_GR_S3 + c.x;
		const int cc = (c.y + 2) * DA_GR_S2 + c.x + 2;
		const float h = gs_base[ci];
		const bool cov = gs_cover[cc] > DA_GR_COVER;
		const float bl = gs_base[ci - 1], br = gs_base[ci + 1];
		const float bd = gs_base[ci - DA_GR_S3], bu = gs_base[ci + DA_GR_S3];
		const float hl = (cov || (gs_cover[cc - 1] > DA_GR_COVER && h < bl + 1.2)) ? h : bl;
		const float hr = (cov || (gs_cover[cc + 1] > DA_GR_COVER && h < br + 1.2)) ? h : br;
		const float hd = (cov || (gs_cover[cc - DA_GR_S2] > DA_GR_COVER && h < bd + 1.2)) ? h : bd;
		const float hu = (cov || (gs_cover[cc + DA_GR_S2] > DA_GR_COVER && h < bu + 1.2)) ? h : bu;
		const float lo = min(min(hl, hr), min(hd, hu));
		const bool none = min(h, lo) < DA_GR_NONE * 0.5;
		const float rise = max(max(abs(hl - h), abs(hr - h)), max(abs(hd - h), abs(hu - h)));
		gs_cliff[k3] = (none || rise > jump) ? 1.0 : 0.0;
	}
	GroupMemoryBarrierWithGroupSync();

	const int2 t = out0 + int2(tid.xy);
	const bool alive = t.x < int(da_gr_rect.z) && t.y < int(da_gr_rect.w) && da_gr_inside(t);
	[branch] if (alive)
	{
		const int2 c4 = int2(tid.xy) + (DA_GR_AP - 5);
		const int radius = int(da_gr_win.w);
		float dist = 1e6;
		[loop] for (int j = -radius; j <= radius; ++j)
		{
			[loop] for (int i = -radius; i <= radius; ++i)
			{
				[branch] if (gs_cliff[(c4.y + j) * DA_GR_S4 + c4.x + i] > 0.5)
					dist = min(dist, length(float2(i, j)) * da_gr_win.x);
			}
		}
		const int2 c0 = int2(tid.xy) + DA_GR_AP;
		const int c2 = (int(tid.y) + DA_GR_AP - 2) * DA_GR_S2 + int(tid.x) + DA_GR_AP - 2;
		const int c3 = (int(tid.y) + DA_GR_AP - 4) * DA_GR_S3 + int(tid.x) + DA_GR_AP - 4;
		float shelter = 0.0;
		[unroll] for (int sj = -2; sj <= 2; ++sj)
			[unroll] for (int si = -2; si <= 2; ++si)
				shelter += step(0.75, gs_cover[c2 + sj * DA_GR_S2 + si]);
		shelter = smoothstep(0.35, 0.9, shelter * (1.0 / 25.0));
		// A pit - a cellar's stairwell, a trench - walled on most sides within a metre keeps most of the sky's snow off its
		// floor: filled to the ground's level, the stairs lay under a flat sheet torn at its walls.
		{
			const float b0 = gs_base[c3];
			float walls = 0.0, all = 0.0;
			[unroll] for (int pj = -4; pj <= 4; pj += 2)
				[unroll] for (int pi = -4; pi <= 4; pi += 2)
				{
					const float bn = gs_base[c3 + pj * DA_GR_S3 + pi];
					walls += (bn > DA_GR_NONE * 0.5 && bn > b0 + 0.8) ? 1.0 : 0.0;
					all += 1.0;
				}
			shelter = max(shelter, 0.85 * smoothstep(0.35, 0.7, walls / all));
		}
		// the opened solid surface (the dilation of the erosion, as above)
		float open = DA_GR_NONE;
		[unroll] for (int oj = -1; oj <= 1; ++oj)
			[unroll] for (int oi = -1; oi <= 1; ++oi)
				open = max(open, gs_ero[(c0.y - 1 + oj) * DA_GR_S1 + c0.x - 1 + oi]);
		const float hg = gs_hg[c2];
		const float surface = gs_base[c3];
		const float top = gs_top[c0.y * DA_GR_S0 + c0.x];
		const float water = gs_wat[c0.y * DA_GR_S0 + c0.x];
		const float taper = saturate(dist / 0.5);
		// a water texel: its surface stands above the solid one (da_gr_surface took it)
		const bool wet = water > DA_GR_NONE * 0.5 && hg == water;
		// the water level within the square of DA_GR_AP texels round the texel, and the Chebyshev distance to
		// the nearest water texel in it: max over the rows of min(row's DA_GR_AP - |dx|, DA_GR_AP - |dz|)
		float lvl = DA_GR_NONE;
		float near = -1.0;
		[loop] for (int dz = -DA_GR_AP; dz <= DA_GR_AP; ++dz)
		{
			const int kr = (c0.y + dz) * DA_GR_T + int(tid.x);
			lvl = max(lvl, gs_lvl_row[kr]);
			near = max(near, min(gs_near_row[kr], float(DA_GR_AP - abs(dz))));
		}
		const float reach = (lvl > DA_GR_NONE * 0.5) ? saturate(near * (2.0 / DA_GR_AP)) : 0.0;
		const int2 addr = da_gr_addr(t);
		u_top[addr] = top;
		u_base[addr] = float4(surface, wet ? -1.0 - taper : taper, shelter, hg);
		u_shore[addr] = float4(open, lvl, reach, 0.0);
	}
}
