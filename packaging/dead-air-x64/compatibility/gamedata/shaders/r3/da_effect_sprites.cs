#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The sprites the processor has made for a frame (EffectPainter.cpp).
#include "da_effect_sprites.h"

StructuredBuffer<EffectDraw> draws : register(t0);
StructuredBuffer<EffectSprite> sprites : register(t1);

uniform float4 da_effect_records;

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
	if (id.x < (uint)da_effect_records.x)
		write_sprite(sprites[id.x], draws[sprites[id.x].draw], id.x);
}
