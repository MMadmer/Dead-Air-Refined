#pragma hlsl 2021
// The sprites of all effects of a frame, four vertices each (EffectPainter.cpp). The vertices are what particle.vs,
// deffer_particle.vs and any shader of a mod for particles read: place, colour, texture, the next frame's texture and the
// blend toward it.

struct EffectDraw
{
	float3 fade;			// of the colour, of the coverage and of the size; 1 is whole
	uint blended;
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

StructuredBuffer<EffectDraw> draws : register(t0);
StructuredBuffer<EffectSprite> sprites : register(t1);
RWByteAddressBuffer vertices : register(u0);

uniform float4 da_effect_records;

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

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
	if (id.x >= (uint)da_effect_records.x)
		return;
	const EffectSprite p = sprites[id.x];
	const EffectDraw e = draws[p.draw];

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
		if (e.blended)
			next = float3(frame_corner(e, (frame + 1) % e.frame_count) - corner, moment - frame);
	}

	const uint at = id.x * 4 * vertex_size;
	put(at, p.pos - across - along, color, float2(from.x, to.y), next);
	put(at + vertex_size, p.pos + across - along, color, from, next);
	put(at + 2 * vertex_size, p.pos - across + along, color, to, next);
	put(at + 3 * vertex_size, p.pos + across + along, color, float2(to.x, from.y), next);
}
