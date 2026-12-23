#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The skinning of the frame (docs/dead-air/VULKAN_RENDERER.md, "Skinning"; Render/Skinning.cpp): every part of a model
// that hangs on more than one bone, from its bind pose through the palettes of this frame and of the previous one.
// A dispatch writes one chunk of the frame's vertices; a group of 64 threads belongs to one part.

RWByteAddressBuffer	skinned_vertices	: register( u0 );	// SkinnedVertex, 32 bytes
RWByteAddressBuffer	skinned_history		: register( u1 );	// the previous position, the bind pose's

#ifdef SKIN_QUANTISED
static const uint	kHistoryStride = 36u;	// and v_model_skinned_0's short4 position, short2 texture coordinates
#else
static const uint	kHistoryStride = 24u;
#endif
static const uint	kVertexStride = 32u;
static const uint	kSourceStride = 48u;

struct skin_part
{
	uint64_t	source;
	uint64_t	palette;
	uint64_t	palette_previous;
	uint		base;
	uint		vertices;
	uint		first_group;
	uint		padding;
};

struct skin_tables
{
	uint64_t	parts;
	uint64_t	group_part;
};
[[vk::push_constant]] skin_tables	tables;

float3x4 skin_bone( uint64_t palette, uint bone )
{
	const uint64_t row = palette + bone * 48u;
	return float3x4( vk::RawBufferLoad<float4>( row, 16 ), vk::RawBufferLoad<float4>( row + 16u, 16 ),
		vk::RawBufferLoad<float4>( row + 32u, 16 ) );
}

// Ten bits an axis, z in the lowest (SkinVertex.h skin_pack_frame).
float3 skin_unpack( uint packed )
{
	return float3( ( packed >> 20 ) & 1023u, ( packed >> 10 ) & 1023u, packed & 1023u ) * ( 2.0f / 1023.0f ) - 1.0f;
}

uint skin_pack( float3 direction )
{
	const uint3 axis = uint3( saturate( direction * 0.5f + 0.5f ) * 1023.0f + 0.5f );
	return axis.z | ( axis.y << 10 ) | ( axis.x << 20 );
}

float skin_largest( float3 direction )
{
	const float3 axis = abs( direction );
	return max( axis.x, max( axis.y, axis.z ) );
}

[numthreads( 64, 1, 1 )]
void main( uint3 group : SV_GroupID, uint thread : SV_GroupIndex )
{
	const uint index = vk::RawBufferLoad<uint>( tables.group_part + group.x * 4u );
	const skin_part part = vk::RawBufferLoad<skin_part>( tables.parts + index * 40u, 8 );
	const uint v = ( group.x - part.first_group ) * 64u + thread;
	if ( v >= part.vertices )
		return;

	const uint64_t source = part.source + v * kSourceStride;
	const float3 bind = vk::RawBufferLoad<float3>( source );
	const uint3 frame = vk::RawBufferLoad<uint3>( source + 12u );
	const uint2 tc = vk::RawBufferLoad<uint2>( source + 24u );
	const uint2 bones = vk::RawBufferLoad<uint2>( source + 32u );
	const uint2 weights = vk::RawBufferLoad<uint2>( source + 40u );
	const uint4 bone = uint4( bones.x & 0xFFFFu, bones.x >> 16, bones.y & 0xFFFFu, bones.y >> 16 );
	const float4 weight = float4( weights.x & 0xFFFFu, weights.x >> 16, weights.y & 0xFFFFu, weights.y >> 16 ) / 65535.0f;

	float3x4 pose = skin_bone( part.palette, bone.x ) * weight.x;
	float3x4 previous = skin_bone( part.palette_previous, bone.x ) * weight.x;
	[unroll] for ( uint i = 1u; i < 4u; ++i )
	{
		[branch] if ( weight[ i ] > 0.0f )
		{
			pose += skin_bone( part.palette, bone[ i ] ) * weight[ i ];
			previous += skin_bone( part.palette_previous, bone[ i ] ) * weight[ i ];
		}
	}

	// The three directions keep their relative lengths: scaled together when one is past what the format holds.
	float3 normal = mul( (float3x3)pose, skin_unpack( frame.x ) );
	float3 tangent = mul( (float3x3)pose, skin_unpack( frame.y ) );
	float3 binormal = mul( (float3x3)pose, skin_unpack( frame.z ) );
	const float scale = 1.0f / max( 1.0f, max( skin_largest( normal ), max( skin_largest( tangent ), skin_largest( binormal ) ) ) );

	const uint at = ( part.base + v ) * kVertexStride;
	skinned_vertices.Store3( at, asuint( mul( pose, float4( bind, 1.0f ) ) ) );
	skinned_vertices.Store3( at + 12u,
		uint3( skin_pack( normal * scale ), skin_pack( tangent * scale ), skin_pack( binormal * scale ) ) );
	skinned_vertices.Store2( at + 24u, tc );

	const uint history = ( part.base + v ) * kHistoryStride;
	skinned_history.Store3( history, asuint( mul( previous, float4( bind, 1.0f ) ) ) );
	skinned_history.Store3( history + 12u, asuint( bind ) );
#ifdef SKIN_QUANTISED
	const int3 p = int3( clamp( floor( mul( pose, float4( bind, 1.0f ) ) * ( 32767.0f / 12.0f ) ), -32768.0f, 32767.0f ) );
	const int2 uv = int2( clamp( floor( asfloat( tc ) * ( 32767.0f / 16.0f ) ), -32768.0f, 32767.0f ) );
	skinned_history.Store3( history + 24u, uint3( ( uint( p.x ) & 0xFFFFu ) | ( uint( p.y ) << 16 ),
		( uint( p.z ) & 0xFFFFu ) | ( 1u << 16 ), ( uint( uv.x ) & 0xFFFFu ) | ( uint( uv.y ) << 16 ) ) );
#endif
}
