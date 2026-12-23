#pragma hlsl 2021
// The sprites of all particles of a frame, four vertices a particle (ParticleQuads.cpp): turned to the camera, along the
// particle's way or into its effect's plane, with the flipbook's frame and the one it blends into. The vertices are what
// particle.vs and deffer_particle.vs read: place, colour, texture, the next frame's texture and the blend toward it.

struct ParticleQuadEffect
{
	float4 frame[3];		// from the particles' space to the world's
	float3 still_top;		// the way of a particle that stands, or the top of its plane
	float fade;				// 1 is whole
	float3 still_right;
	uint flags;
	float2 velocity_scale;
	float2 frame_size;
	uint frame_columns;
	uint frame_count;
	uint2 pad;
};

struct ParticleQuadRecord
{
	float3 pos;
	float rotation;
	float2 size;
	uint color;
	uint effect;
	float3 vel;
	uint frame_backward;	// in 1/255 of a frame; the upper half is set when the flipbook runs from its end
};

#define ALIGNED_TO_PATH		1
#define STILL_IN_PLANE		2
#define MOVING_FACES_WAY	4
#define FRAMED				8
#define BLENDED				16
#define FADES_COLOR			32
#define FADES_ALPHA			64
#define FADES_SIZE			128

StructuredBuffer<ParticleQuadEffect> effects : register(t0);
StructuredBuffer<ParticleQuadRecord> records : register(t1);
RWByteAddressBuffer vertices : register(u0);

uniform float4 da_particle_camera_top;		// w: how many records there are
uniform float4 da_particle_camera_right;
uniform float4 da_particle_camera_way;

static const uint vertex_size = 36;

float3 to_world(ParticleQuadEffect e, float3 way)
{
	return float3(dot(e.frame[0].xyz, way), dot(e.frame[1].xyz, way), dot(e.frame[2].xyz, way));
}

float2 frame_corner(ParticleQuadEffect e, uint frame)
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
	if (id.x >= (uint)da_particle_camera_top.w)
		return;
	const ParticleQuadRecord p = records[id.x];
	const ParticleQuadEffect e = effects[p.effect];

	const float speed = length(p.vel);
	const bool moves = speed >= 0.0000001f;
	const float3 way = moves ? p.vel / speed : 0.0f;

	float3 top = da_particle_camera_top.xyz, right = da_particle_camera_right.xyz;
	if (e.flags & ALIGNED_TO_PATH)
	{
		if (moves && (e.flags & MOVING_FACES_WAY))
		{
			const float3 up = abs(way.y) > 0.99f ? float3(0, 0, 1) : float3(0, 1, 0);
			const float3 side = normalize(cross(up, way));
			top = to_world(e, normalize(cross(way, side)));
			right = to_world(e, side);
		}
		else if (!moves && (e.flags & STILL_IN_PLANE))
		{
			top = to_world(e, e.still_top);
			right = to_world(e, e.still_right);
		}
		else
		{
			top = to_world(e, moves ? way : e.still_top);
			right = cross(top, da_particle_camera_way.xyz);
			const float width = length(right);
			right = width > 0.0f ? right / width : right;
		}
	}

	float2 radius = p.size * 0.5f + speed * e.velocity_scale;
	if (e.flags & FADES_SIZE)
		radius *= e.fade;
	float s, c;
	sincos(p.rotation, s, c);
	const float3 along = radius.x * (top * s + right * c);
	const float3 across = radius.y * (top * c - right * s);

	uint color = p.color;
	if (e.fade < 1.0f && (e.flags & (FADES_COLOR | FADES_ALPHA)))
	{
		uint4 parts = uint4(color >> 24, color >> 16 & 255, color >> 8 & 255, color & 255);
		parts.x = (uint)(parts.x * e.fade + 0.5f);
		if (e.flags & FADES_COLOR)
			parts.yzw = (uint3)(parts.yzw * e.fade + 0.5f);
		color = parts.x << 24 | parts.y << 16 | parts.z << 8 | parts.w;
	}

	float2 from = 0.0f, to = 1.0f;
	float3 next = 0.0f;
	if (e.flags & FRAMED)
	{
		const uint moment = p.frame_backward & 0xffff;
		const uint frame = moment / 255 % e.frame_count;
		from = frame_corner(e, frame);
		to = from + e.frame_size;
		if (e.flags & BLENDED)
		{
			// Backward the end of a frame comes first, and the frame before it is the next.
			const bool backward = p.frame_backward >> 16;
			const float part = (moment % 255) / 255.0f;
			next.xy = frame_corner(e, (frame + (backward ? e.frame_count - 1 : 1)) % e.frame_count) - from;
			next.z = backward ? 1.0f - part : part;
		}
	}

	const float3 pos = float3(dot(e.frame[0], float4(p.pos, 1.0f)), dot(e.frame[1], float4(p.pos, 1.0f)),
		dot(e.frame[2], float4(p.pos, 1.0f)));
	const uint at = id.x * 4 * vertex_size;
	put(at, pos - across - along, color, float2(from.x, to.y), next);
	put(at + vertex_size, pos + across - along, color, from, next);
	put(at + 2 * vertex_size, pos - across + along, color, to, next);
	put(at + 3 * vertex_size, pos + across + along, color, float2(to.x, from.y), next);
}
