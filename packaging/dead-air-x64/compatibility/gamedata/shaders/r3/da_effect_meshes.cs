#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The meshes the processor has made for a frame: the instances of each model lie side by side.
#include "da_effect_meshes.h"

StructuredBuffer<EffectMeshDraw> draws : register(t0);
StructuredBuffer<EffectMesh> meshes : register(t1);
StructuredBuffer<uint> order : register(t2);

RWByteAddressBuffer instances : register(u0);

uniform float4 da_effect_records;

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
	if (id.x >= (uint)da_effect_records.x)
		return;
	const EffectMesh p = meshes[order[id.x]];
	instances.Store<MeshInstance>(id.x * 112, instance_of(p, draws[p.draw]));
}
