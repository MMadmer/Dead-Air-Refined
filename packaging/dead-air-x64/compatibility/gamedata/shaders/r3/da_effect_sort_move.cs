#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Sorting the effects' particles: the keys of a part go to their places, those with the same digit in the order they had.
#include "da_effect_sort.h"

ByteAddressBuffer keys : register(t0);
ByteAddressBuffer counts : register(t1);
RWByteAddressBuffer sorted : register(u0);

#define WAVES 16			// of eight lanes at the least

groupshared uint waves_come;
groupshared uint found[WAVES * SORT_DIGITS];	// by each wave
groupshared uint starts[SORT_DIGITS];		// of the digits among all keys

// The bits of the lanes before this one, in a word of the four.
uint below(uint lane, uint word) { return lane >= word * 32 + 32 ? ~0u : lane > word * 32 ? (1u << (lane - word * 32)) - 1 : 0; }

[numthreads(SORT_LANES, 1, 1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex)
{
	for (uint k = 0; k < WAVES * SORT_DIGITS / SORT_LANES; ++k)
		found[k * SORT_LANES + lane] = 0;
	starts[lane] = counts.Load(total_place(lane));
	starts[lane + SORT_LANES] = counts.Load(total_place(lane + SORT_LANES));
	if (lane == 0)
		waves_come = 0;
	GroupMemoryBarrierWithGroupSync();

	uint wave = 0;
	if (WaveIsFirstLane())
		InterlockedAdd(waves_come, 1, wave);
	wave = WaveReadLaneFirst(wave);
	const uint lanes = WaveGetLaneCount(), first = group.x * SORT_PART + wave * lanes * SORT_EACH;
	const uint4 all = WaveActiveBallot(true);

	uint2 mine[SORT_EACH];
	uint place[SORT_EACH];
	for (uint i = 0; i < SORT_EACH; ++i)
	{
		const uint at = first + i * lanes + WaveGetLaneIndex();
		mine[i] = at < sort_keys ? keys.Load2(at * 8) : ~0u;
		const uint digit = digit_of(mine[i].x);
		// Who of the wave has the same digit.
		uint4 same = all;
		for (uint bit = 0; bit < 8; ++bit)
		{
			const bool one = digit >> bit & 1;
			const uint4 ones = WaveActiveBallot(one);
			same &= one ? ones : ~ones;
		}
		const uint own = WaveGetLaneIndex();
		const uint4 lower = uint4(below(own, 0), below(own, 1), below(own, 2), below(own, 3));
		const uint4 before = countbits(same & lower), whole = countbits(same);
		const uint rank = before.x + before.y + before.z + before.w;
		const uint cell = wave * SORT_DIGITS + digit;
		place[i] = found[cell] + rank;
		GroupMemoryBarrierWithGroupSync();
		if (rank == 0)
			found[cell] += whole.x + whole.y + whole.z + whole.w;
		GroupMemoryBarrierWithGroupSync();
	}

	// What the waves before have of each digit, and all keys with a lower one.
	for (uint half_of = 0; half_of < 2; ++half_of)
	{
		uint sum = 0;
		for (uint w = 0; w < waves_come; ++w)
		{
			const uint cell = w * SORT_DIGITS + half_of * SORT_LANES + lane;
			const uint its = found[cell];
			found[cell] = sum;
			sum += its;
		}
	}
	const uint totals[2] = { starts[lane], starts[lane + SORT_LANES] };
	GroupMemoryBarrierWithGroupSync();
	for (uint level = 1; level < SORT_DIGITS; level <<= 1)
	{
		for (uint half_at = 0; half_at < 2; ++half_at)
		{
			const uint digit = half_at * SORT_LANES + lane;
			if (digit & level)
				starts[digit] += starts[(digit & ~(level * 2 - 1)) + level - 1];
		}
		GroupMemoryBarrierWithGroupSync();
	}
	starts[lane] -= totals[0];
	starts[lane + SORT_LANES] -= totals[1];
	GroupMemoryBarrierWithGroupSync();

	for (uint j = 0; j < SORT_EACH; ++j)
	{
		if (first + j * lanes + WaveGetLaneIndex() >= sort_keys)
			continue;
		const uint digit = digit_of(mine[j].x);
		const uint to = starts[digit] + counts.Load(count_place(digit, group.x)) + found[wave * SORT_DIGITS + digit] + place[j];
		sorted.Store2(to * 8, mine[j]);
	}
}
