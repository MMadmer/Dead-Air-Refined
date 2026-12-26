#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A sprite of an effect becomes the four vertices particle.vs, deffer_particle.vs and any shader of a mod for particles
// read: place, colour, texture, the next frame's texture and the blend toward it.
#ifndef DA_EFFECT_SPRITES_H
#define DA_EFFECT_SPRITES_H

struct EffectDraw
{
	float3 fade;			// of the colour, of the coverage and of the size; 1 is whole
	uint seen;				// the lowest bit: blended into its next frame; the rest: how fast it is lost near surfaces (particle.ps)
	uint frame_columns;
	uint frame_count;		// 0 when the texture has no frames
	float2 frame_size;
};

struct EffectSprite
{
	float3 pos;
	uint draw;
	uint2 color;			// halves from here on
	uint2 along_frame;
	uint2 across;
	uint2 uv;
	uint2 material;
	uint2 velocity;
};

RWByteAddressBuffer vertices : register(u0);

static const uint vertex_size = 36;

float4 halves(uint2 v) { return float4(f16tof32(v.x), f16tof32(v.x >> 16), f16tof32(v.y), f16tof32(v.y >> 16)); }

float2 frame_corner(EffectDraw e, uint frame)
{
	return float2(frame % e.frame_columns, frame / e.frame_columns) * e.frame_size;
}

void put(uint at, float3 pos, uint color, float2 tc, float3 next)
{
	vertices.Store3(at, asuint(pos));
	vertices.Store(at + 12, color);
	vertices.Store2(at + 16, asuint(tc));
	vertices.Store3(at + 24, asuint(float3(tc + next.xy, next.z)));
}

// Goes with the blend toward the next frame, which is below 1.
float softness(EffectDraw e) { return float(e.seen & ~1u); }

// The sprite with this number among the vertices.
void write_sprite(EffectSprite p, EffectDraw e, uint place)
{
	const float4 along_frame = halves(p.along_frame);
	const float3 along = along_frame.xyz * e.fade.z;
	const float3 across = halves(p.across).xyz * e.fade.z;

	const float4 c = saturate(halves(p.color) * float4(e.fade.xxx, e.fade.y));
	const uint4 parts = (uint4)(c * 255.0f + 0.5f);
	const uint color = parts.w << 24 | parts.x << 16 | parts.y << 8 | parts.z;

	const float4 uv = halves(p.uv);
	float2 from = uv.xy, to = uv.xy + uv.zw;
	float3 next = 0.0f;
	if (e.frame_count)
	{
		const float moment = along_frame.w - floor(along_frame.w / e.frame_count) * e.frame_count;
		const uint frame = min((uint)moment, e.frame_count - 1);
		const float2 corner = frame_corner(e, frame);
		from = corner + from * e.frame_size;
		to = corner + to * e.frame_size;
		if (e.seen & 1)
			next = float3(frame_corner(e, (frame + 1) % e.frame_count) - corner, moment - frame);
	}
	next.z += softness(e);

	const uint at = place * 4 * vertex_size;
	put(at, p.pos - across - along, color, float2(from.x, to.y), next);
	put(at + vertex_size, p.pos + across - along, color, from, next);
	put(at + 2 * vertex_size, p.pos - across + along, color, to, next);
	put(at + 3 * vertex_size, p.pos + across + along, color, float2(to.x, from.y), next);
}

#endif
