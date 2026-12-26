#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The draws of meshes that live on the video card: how many instances each part of a model has (EffectCard.cpp).

struct Part
{
	uint indices;
	uint first_index;
	uint first_vertex;
	uint counter;
};

ByteAddressBuffer parts : register(t0);
ByteAddressBuffer counts : register(t1);
RWByteAddressBuffer args : register(u0);

cbuffer effect_card : register(b0)
{
	uint parts_count;
};

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
	if (id.x >= parts_count)
		return;
	const Part part = parts.Load<Part>(id.x * 16);
	args.Store4(id.x * 20, uint4(part.indices, counts.Load(part.counter * 4), part.first_index, part.first_vertex));
	args.Store(id.x * 20 + 16, 0);
}
