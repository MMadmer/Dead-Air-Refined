#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The maps of prints in soft ground (da_prints.cpp) for the passes that write them. A word is the snow's trail map's
// (da_snow_trail.h), so its passes clear and scroll these too: the high half falls from 0xFFFF at level ground to 0 at
// DA_PR_CAP under it, the low half is 0 where something pressed; 0xFFFFFFFF is ground nothing pressed.
#ifndef DA_PRINTS_COMMON_H
#define DA_PRINTS_COMMON_H

#define DA_PR_UNTOUCHED	0xFFFFFFFFu
#define DA_PR_CAP		0.12	// m (prints::k_cap)
#define DA_PR_SLOPE		2.0		// metres a metre, the steepest the terrain's texture holds (prints::k_slope_cap)

// World texel modulo the map size; every world texel of a level is above -256 n.
int2 da_pr_wrap(int2 t, int n)
{
	return int2(uint2(t + n * 256) % uint(n));
}

uint da_pr_word(float depth)
{
	return (0xFFFFu - uint(saturate(depth / DA_PR_CAP) * 65535.0 + 0.5)) << 16;
}

// Metres under the ground round it; 0 where nothing pressed.
float da_pr_depth(uint word)
{
	return float(0xFFFFu - (word >> 16)) * (DA_PR_CAP / 65535.0);
}

// The first texel of a tile of 64 (x | z << 16, each biased by 32768).
int2 da_pr_tile(uint tile)
{
	return (int2(int(tile & 0xFFFFu), int(tile >> 16)) - 32768) * 64;
}

#endif // DA_PRINTS_COMMON_H
