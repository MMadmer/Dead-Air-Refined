#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A cell's record: field_cells of xrEffects/Play/Show.cpp, eight halves.
#ifndef DA_EFFECT_VOLUME_CELLS_H
#define DA_EFFECT_VOLUME_CELLS_H

ByteAddressBuffer records : register(t0);

uniform float4 da_volume_records;	// x: where they begin, in sixteen words, yz: the bricks before the next along y and z

struct VolumeCell
{
	float3 glow;
	float density;
	float3 color;
	float wall;		// 1: solid, nothing of the gas is in it
};

VolumeCell da_volume_cell(uint3 brick, uint3 at)
{
	const uint page = brick.x + brick.y * uint(da_volume_records.y) + brick.z * uint(da_volume_records.z);
	const uint4 words = records.Load4(uint(da_volume_records.x) * 64u + (page * 64u + at.x + at.y * 4u + at.z * 16u) * 16u);
	VolumeCell made;
	made.glow = float3(f16tof32(words.x), f16tof32(words.x >> 16), f16tof32(words.y));
	made.density = max(f16tof32(words.y >> 16), 0.0f);
	made.color = float3(f16tof32(words.z), f16tof32(words.z >> 16), f16tof32(words.w));
	made.wall = saturate(f16tof32(words.w >> 16));
	return made;
}

#endif
