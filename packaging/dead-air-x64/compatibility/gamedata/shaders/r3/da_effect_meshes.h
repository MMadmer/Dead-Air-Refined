#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The meshes of the effects (EffectPainter.cpp): a record of a particle becomes an instance of a model.
#ifndef DA_EFFECT_MESHES_H
#define DA_EFFECT_MESHES_H

#include "da_mesh_instance.h"

struct EffectMeshDraw
{
	uint3 light;			// MeshInstance
	float fade;				// of the size
	float seconds;			// of the frame
	uint meshes;			// how many models there are to choose from
	uint2 unused;
};

struct EffectMesh
{
	float3 pos;
	uint draw;
	uint2 turn;				// halves from here on
	uint2 scale_frame;
	uint2 color;
	uint2 material;
	uint2 velocity;
	int mesh;
	uint unused;
};

float4 halves(uint2 v) { return float4(f16tof32(v.x), f16tof32(v.x >> 16), f16tof32(v.y), f16tof32(v.y >> 16)); }

uint model_of(EffectMesh p, EffectMeshDraw e) { return (uint)clamp(p.mesh, 0, (int)e.meshes - 1); }

MeshInstance instance_of(EffectMesh p, EffectMeshDraw e)
{
	MeshInstance made;
	rows_of(normalize(halves(p.turn)), halves(p.scale_frame).xyz * e.fade, p.pos, made.world);
	made.before = made.world;
	const float3 moved = halves(p.velocity).xyz * e.seconds;
	made.before[0].w -= moved.x;
	made.before[1].w -= moved.y;
	made.before[2].w -= moved.z;
	made.light = uint4(e.light, 0);
	return made;
}

#endif
