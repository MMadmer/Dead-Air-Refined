#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The marks the world carries (da_decals.cpp): a box projects its picture onto what the G-buffer holds inside it. The
// surface's place comes from the depth buffer, its normal from the depths beside it, the picture's footprint from the
// plane the two make - no difference between neighbouring pixels, so an edge of the geometry leaves no seam in the mark.
#ifndef DA_DECAL_H
#define DA_DECAL_H

#include "common.h"
#include "da_light_units.h"
#include "da_first_person.h"

struct v2p_decal
{
	nointerpolation float4 c : TEXCOORD0;	// the box's centre in view space; w: the mark's strength
	nointerpolation float4 x : TEXCOORD1;	// its half axes, each over the square of its length; w: the colour of no mark
	nointerpolation float4 y : TEXCOORD2;	// w: 1, the picture's colour fades to that one
	nointerpolation float4 z : TEXCOORD3;	// w: 1, its alpha fades to nothing
	nointerpolation float4 part : TEXCOORD4;	// of the picture: its corner and its size
	nointerpolation float4 tint : TEXCOORD5;	// w: how high over the surface the grass takes the mark, in depths of the box; 0 on a surface
	float4 hpos : SV_Position;
};

#ifdef DA_DECAL_BLOOD
// Blood takes its share of what is seen through it and gives its own colour for it: laid over itself again and again it
// comes to deep blood, where a picture multiplied into the surface would come to black.
#define DA_DECAL_DEEP	float3( 0.065f, 0.010f, 0.012f )
struct fo_decal
{
	[[vk::location(0), vk::index(0)]] float4 own : SV_Target0;
	[[vk::location(0), vk::index(1)]] float4 through : SV_Target1;
};

fo_decal da_decal_out( float4 mark )
{
	fo_decal o;
	o.through = float4( 2.0f * mark.rgb, 1.0f );	// the pictures of blood are multiplied twice over: a half changes nothing
	o.own = float4( DA_DECAL_DEEP * saturate( 1.0f - o.through.rgb ), 0.0f );
	return o;
}
#else
struct fo_decal
{
	float4 mark : SV_Target0;
};

fo_decal da_decal_out( float4 mark )
{
	fo_decal o;
	o.mark = mark;
	return o;
}
#endif

struct DaDecal
{
	float4 mark;	// the picture as its blend takes it, faded
	float cover;	// the share of the surface the mark took
	float2 uv, dx, dy;	// the place in the picture and its change over a pixel
	float3 N;	// the surface's normal, toward the eye
};

// The slopes of a surface against the picture where the mark begins to fade and where it is gone, as cosines.
#define DA_DECAL_FACING	0.35f
#define DA_DECAL_EDGE	0.15f

SamplerState smp_da_decal;

// The point of the view ray through a pixel (its centre), on the plane dot(N, p) = plane.
float3 da_decal_on_plane( float2 pixel, float3 N, float plane )
{
	const float3 ray = float3( pixel * pos_decompression_params.zw - pos_decompression_params.xy, 1.0f );
	return ray * ( plane / min( dot( N, ray ), -1e-3f ) );
}

float da_decal_cover( float4 t, v2p_decal I )
{
	const float lum = dot( t.rgb, DA_LUMINANCE );
	return t.a * lerp( 1.0f, saturate( abs( lum - I.x.w ) * 3.0f / max( I.x.w, 1.0f - I.x.w ) ), I.y.w );
}

float4 da_decal_sample( DaDecal d, float2 shift )
{
	return s_base.SampleGrad( smp_da_decal, d.uv + shift, d.dx, d.dy );
}

// The picture at a point of a surface with the normal N, `strength` of it.
DaDecal da_decal_at( v2p_decal I, float3 P, float3 N, float strength )
{
	const float plane = dot( N, P );
	const float3 px = da_decal_on_plane( I.hpos.xy + float2( 1.0f, 0.0f ), N, plane ) - P;
	const float3 py = da_decal_on_plane( I.hpos.xy + float2( 0.0f, 1.0f ), N, plane ) - P;
	DaDecal d;
	d.uv = 0.5f + 0.5f * float2( dot( P - I.c.xyz, I.x.xyz ), -dot( P - I.c.xyz, I.y.xyz ) );
	d.dx = 0.5f * float2( dot( px, I.x.xyz ), -dot( px, I.y.xyz ) );
	d.dy = 0.5f * float2( dot( py, I.x.xyz ), -dot( py, I.y.xyz ) );
	d.uv = I.part.xy + d.uv * I.part.zw;
	d.dx *= I.part.zw;
	d.dy *= I.part.zw;
	d.N = N;

	float4 t = da_decal_sample( d, 0.0f );
	t.rgb *= I.tint.rgb;
	d.cover = da_decal_cover( t, I ) * strength;
	d.mark = float4( lerp( t.rgb, I.x.www, ( 1.0f - strength ) * I.y.w ), t.a * lerp( 1.0f, strength, I.z.w ) );
	return d;
}

// The place of the scene a pixel shows, and that place in the box: -1..1 every way where the box holds it.
float3 da_decal_scene( float2 pixel, float depth )
{
	const float z = da_depth_to_view( depth );
	return float3( z * ( pixel * pos_decompression_params.zw - pos_decompression_params.xy ), z );
}

float3 da_decal_in_box( v2p_decal I, float3 P )
{
	return float3( dot( P - I.c.xyz, I.x.xyz ), dot( P - I.c.xyz, I.y.xyz ), dot( P - I.c.xyz, I.z.xyz ) );
}

// False where the box holds no surface of this pixel's.
bool da_decal( v2p_decal I, out DaDecal d )
{
	d = (DaDecal)0;
	const int2 pixel = int2( I.hpos.xy );
	const float depth = s_depth_copy.Load( int3( pixel, 0 ) ).x;
	if ( da_first_person_depth( depth ) )
		return false;
	const float3 P = da_decal_scene( I.hpos.xy, depth );
	const float3 b = da_decal_in_box( I, P );
	const float high = I.tint.w;
	if ( any( abs( b.xy ) > 1.0f ) || b.z > 1.0f || b.z < -max( high, 1.0f ) )
		return false;
	// A blade has no side of its own the mark could lie on: it takes what fell past it, the more the lower.
	[branch] if ( high > 0.0f )
	{
		d = da_decal_at( I, P, -normalize( I.z.xyz ), I.c.w * smoothstep( 0.0f, 0.7f, 1.0f + b.z / high ) );
		return true;
	}

	// Along each axis the neighbour nearer in depth: the other may lie on another surface.
	const float4 beside = float4( s_depth_copy.Load( int3( pixel - int2( 1, 0 ), 0 ) ).x, s_depth_copy.Load( int3( pixel + int2( 1, 0 ), 0 ) ).x,
		s_depth_copy.Load( int3( pixel - int2( 0, 1 ), 0 ) ).x, s_depth_copy.Load( int3( pixel + int2( 0, 1 ), 0 ) ).x );
	const float4 off = abs( beside - depth );
	const float2 side = float2( off.x < off.y ? -1.0f : 1.0f, off.z < off.w ? -1.0f : 1.0f );
	const float3 dx = da_decal_scene( I.hpos.xy + float2( side.x, 0.0f ), side.x < 0.0f ? beside.x : beside.y ) - P;
	const float3 dy = da_decal_scene( I.hpos.xy + float2( 0.0f, side.y ), side.y < 0.0f ? beside.z : beside.w ) - P;
	const float3 across = cross( dx, dy );
	const float3 N = normalize( dot( across, P ) > 0.0f ? -across : across );

	// The box looks into the surface it was made on.
	const float facing = -dot( N, normalize( I.z.xyz ) );
	const float strength = I.c.w * smoothstep( DA_DECAL_EDGE, DA_DECAL_FACING, facing ) * saturate( ( 1.0f - abs( b.z ) ) * 4.0f );
	if ( strength <= 0.0f )
		return false;
	d = da_decal_at( I, P, N, strength );
	return true;
}

#endif // DA_DECAL_H
