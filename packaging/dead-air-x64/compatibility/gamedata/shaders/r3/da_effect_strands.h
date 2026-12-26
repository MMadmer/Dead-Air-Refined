#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The ribbons of particles that live on the video card (EffectCard.cpp). The points of all of them are sorted by their
// renderer, their ribbon and their order. Then each point learns, by sums over those before it, where its quads go, how far
// along its ribbon it is and which ribbon that is.
#ifndef DA_EFFECT_STRANDS_H
#define DA_EFFECT_STRANDS_H

#include "da_effect_ribbon_point.h"

#define STRAND_NAME_BITS 20		// of a key, below its renderer's
#define STRAND_BLOCK 1024		// points of a group
#define STRAND_LANES 64
#define STRAND_EACH (STRAND_BLOCK / STRAND_LANES)
#define STRAND_MOST_STEPS 16

cbuffer effect_strands : register(b0)
{
	uint strand_points;		// room for so many
	uint strand_blocks;
	uint strand_draws;
	uint strand_first;		// group or piece
};

// EffectCard::Strands
struct StrandEye
{
	float3 position;
	float size_at_one;
	float3 forward;
	float unused;
};
struct Strands
{
	uint records;		// of the renderer, the first
	uint counter;
	uint room;			// quads
	uint vertices;		// the first quad among them
	uint steps;			// 0: as the bend asks for
	uint turns;
	uint shape;			// 1: a tube; from the second bit on: the texture goes over 0 the whole ribbon, 1 a metre, 2 as it is given
	float tiles;
};

StrandEye eye_of(ByteAddressBuffer papers) { return papers.Load<StrandEye>(0); }
Strands strands_of(ByteAddressBuffer papers, uint draw) { return papers.Load<Strands>(32 + draw * 32); }

// Parts of the buffer of sums: three for each point, three for each block, where each ribbon begins, the quads of each renderer.
uint sums_at(uint i) { return i * 12; }
uint block_at(uint block) { return (strand_points + block) * 12; }
uint begin_at(uint ribbon) { return (strand_points + strand_blocks) * 12 + ribbon * 4; }
uint range_at(uint draw) { return begin_at(strand_points + 1) + draw * 8; }

#endif
