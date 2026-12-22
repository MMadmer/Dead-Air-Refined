#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Blade grass, the evaluate kernel's dispatch (Vulkan): the lanes the select kernel listed, 64 to a group.

#include "da_grass_common.h"

RWByteAddressBuffer	da_grass_counts	: register(u0);	// [GRASS_COUNT_LIST] the lanes listed
RWByteAddressBuffer	da_grass_split_args	: register(u1);	// the evaluate kernel's group counts

uniform float4	da_grass_split;		// x the list's capacity (lanes)

[numthreads(1, 1, 1)]
void main()
{
	const uint n = min(da_grass_counts.Load(GRASS_COUNT_LIST * 4u), uint(da_grass_split.x));
	da_grass_split_args.Store3(0u, uint3((n + 63u) / 64u, 1u, 1u));
}
