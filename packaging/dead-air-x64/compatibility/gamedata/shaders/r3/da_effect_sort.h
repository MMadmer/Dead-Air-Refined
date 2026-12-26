#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The keys of the effects' particles are sorted eight bits at a time, the lowest first (EffectCard.cpp). A part of the keys
// is counted by one group; the counts of a digit lie side by side, one for each part.
#ifndef DA_EFFECT_SORT_H
#define DA_EFFECT_SORT_H

#define SORT_LANES 128
#define SORT_EACH 16			// keys of a lane
#define SORT_PART (SORT_LANES * SORT_EACH)
#define SORT_DIGITS 256

cbuffer effect_sort : register(b0)
{
	uint sort_keys;
	uint sort_parts;
	uint sort_shift;
};

uint digit_of(uint key) { return key >> sort_shift & (SORT_DIGITS - 1); }
uint count_place(uint digit, uint part) { return (digit * sort_parts + part) * 4; }
uint total_place(uint digit) { return (SORT_DIGITS * sort_parts + digit) * 4; }

#endif
