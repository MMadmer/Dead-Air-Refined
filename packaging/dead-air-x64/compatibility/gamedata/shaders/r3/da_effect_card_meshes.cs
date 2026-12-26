#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The meshes of particles that live on the video card (EffectCard.cpp). A group takes 64 of a drawing; each model has its own
// place among the instances and its own count.
#include "da_effect_meshes.h"

struct Drawing
{
	uint records;
	uint counter;
	uint first;			// of its instances; those of the next model follow after `room`
	uint room;
	uint counts;		// of its instances, one for each model
	uint3 unused;
};

StructuredBuffer<EffectMeshDraw> draws : register(t0);
ByteAddressBuffer records : register(t1);
ByteAddressBuffer seen : register(t2);
ByteAddressBuffer papers : register(t3);	// the drawings, then the groups: a drawing and which 64 of it

RWByteAddressBuffer instances : register(u0);
RWByteAddressBuffer counts : register(u1);

cbuffer effect_card : register(b0)
{
	uint first_group;	// in the words of the papers
};

[numthreads(64, 1, 1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex)
{
	const uint entry = papers.Load((first_group + group.x) * 4);
	const Drawing drawing = papers.Load<Drawing>((entry >> 18) * 32);
	const uint at = (entry & 0x3ffff) * 64 + lane;
	if (at >= seen.Load(drawing.counter * 4))
		return;
	const EffectMesh p = records.Load<EffectMesh>((drawing.records + at) * 64);
	const EffectMeshDraw e = draws[p.draw];
	const uint model = model_of(p, e);
	uint place;
	counts.InterlockedAdd((drawing.counts + model) * 4, 1, place);
	instances.Store<MeshInstance>((drawing.first + model * drawing.room + place) * 112, instance_of(p, e));
}
