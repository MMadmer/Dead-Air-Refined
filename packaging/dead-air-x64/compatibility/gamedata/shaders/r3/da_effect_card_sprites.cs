#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The sprites of particles that live on the video card (EffectCard.cpp). A group takes 64 of a drawing, in the order they
// are drawn.
#include "da_effect_sprites.h"

struct Drawing
{
	uint records;
	uint keys;		// where its sorted ones begin, all bits when it is not sorted
	uint counter;
	uint vertices;		// its first sprite among them
};

StructuredBuffer<EffectDraw> draws : register(t0);
ByteAddressBuffer records : register(t1);
ByteAddressBuffer keys : register(t2);
ByteAddressBuffer seen : register(t3);
ByteAddressBuffer papers : register(t4);	// the drawings, then the groups: a drawing and which 64 of it

cbuffer effect_card : register(b0)
{
	uint first_group;	// in the words of the papers
};

[numthreads(64, 1, 1)]
void main(uint3 group : SV_GroupID, uint lane : SV_GroupIndex)
{
	const uint entry = papers.Load((first_group + group.x) * 4);
	const Drawing drawing = papers.Load<Drawing>((entry >> 18) * 16);
	const uint at = (entry & 0x3ffff) * 64 + lane;
	if (at >= seen.Load(drawing.counter * 4))
		return;
	const uint record = drawing.keys == ~0u ? drawing.records + at : keys.Load((drawing.keys + at) * 8 + 4);
	const EffectSprite sprite = records.Load<EffectSprite>(record * 64);
	write_sprite(sprite, draws[sprite.draw], drawing.vertices + at);
}
