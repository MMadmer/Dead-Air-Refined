#ifndef	rt_common_hlsli_included
#define	rt_common_hlsli_included

// The ray tracing passes (DXC, cs_6_5, HLSL 2021): the bindings of the one RT root signature
// (da_rt_device.cpp), the view every pass carries at the head of its constants, and the maths the
// passes share. Every pass declares its own constants (b0), inputs (t0-t15) and outputs (u0-u7).

#include "gbuffer_pack.h"

// Static world, trees and moving objects, split by what may cast which shadow (dxr.md 3.3).
#define RT_MASK_STATIC			0x01
#define RT_MASK_STATIC_ALPHA	0x02
#define RT_MASK_FOLIAGE			0x04
#define RT_MASK_TRUNK			0x08
#define RT_MASK_DYNAMIC			0x10
#define RT_MASK_SKINNED			0x20
// Static geometry whose shader has no shadow pass: the cascades never saw it cast.
#define RT_MASK_NOSHADOW		0x40
// The player's first-person shadow model and what it carries: it casts the sun's shadow and the shadows of the lamps
// around him, never of a lamp he carries; the light gathering rays pass it (the eye sits inside it).
#define RT_MASK_ACTOR			0x80
// Shadow rays see the static world, the moving objects and characters near the camera and the player's first-person
// shadow model (the near and middle cascades leave all of those to them); never vegetation, whose drawn crowns and
// blades are not the scene's stand-ins and keep their swaying cascades.
#define RT_RAYS_SHADOW			( RT_MASK_STATIC | RT_MASK_STATIC_ALPHA | RT_MASK_DYNAMIC | RT_MASK_SKINNED | RT_MASK_ACTOR )
#define RT_RAYS_SHADOW_LAMP_CARRIED	( RT_RAYS_SHADOW & ~RT_MASK_ACTOR )
#define RT_RAYS_SHADOW_EYE		( RT_RAYS_SHADOW & ~RT_MASK_ACTOR )
#define RT_RAYS_AO				( RT_MASK_STATIC | RT_MASK_STATIC_ALPHA | RT_MASK_TRUNK | RT_MASK_DYNAMIC | RT_MASK_SKINNED | RT_MASK_NOSHADOW )
#define RT_RAYS_REFLECTION		0xFF

// RtView.scene.z
#define RT_VIEW_GBUFFER_PACKED	0x1		// GBUFFER_OPTIMIZATION: normal and hemi live in the position target
#define RT_VIEW_HISTORY_VALID	0x2		// the histories hold the previous frame
#define RT_VIEW_VELOCITY		0x4		// the motion vectors were drawn this frame

#ifdef GRIZZLY_VULKAN
// Vulkan: one register space, the scene after the passes' inputs (da_rt_device.cpp binds it at t16).
RaytracingAccelerationStructure	rt_scene		: register( t16 );
#else
RaytracingAccelerationStructure	rt_scene		: register( t0, space2 );
#endif
#ifdef GRIZZLY_SPIRV
// Vulkan: the device's bindless set (xrvk::kBindlessSet), one index space for both arrays, and the
// tables and the raw output by device address (DaRtDispatch, the push constants).
[[vk::binding( 0, 7 )]] Texture2D			rt_textures[];
[[vk::binding( 1, 7 )]] ByteAddressBuffer	rt_buffers[];
struct RtAddresses
{
	uint64_t	table[ 4 ];
	uint64_t	raw_output;
};
[[vk::push_constant]] RtAddresses			rt_addresses;
#else
// Bindless: the layer's persistent range, indexed by the geometry tables.
Texture2D						rt_textures[]	: register( t0, space100 );
ByteAddressBuffer				rt_buffers[]	: register( t0, space101 );
#endif

SamplerState					rt_linear_wrap	: register( s0 );	// anisotropic 4
SamplerState					rt_point_clamp	: register( s1 );
SamplerState					rt_linear_clamp	: register( s2 );
SamplerComparisonState			rt_compare		: register( s3 );	// less-equal

// The camera of this frame (DaRtView, da_rt_passes.cpp). Matrices are row-major and apply as
// mul( float4( p, 1 ), m ), like the engine's Fmatrix.
struct RtView
{
	row_major float4x4	view;			// world -> view
	row_major float4x4	inv_view;		// view -> world
	row_major float4x4	vp;				// world -> clip, this frame, unjittered
	row_major float4x4	vp_prev;		// the same for the previous frame
	float4				pos_decompress;	// view ray of a render pixel: z * ( pos * zw - xy ), jitter folded in
	float4				proj;			// x projection _33, y _43, z tan( vertical fov / 2 ), w view z of the far plane
	float4				size;			// render width, height, 1 / width, 1 / height
	float4				camera;			// world position; w seconds
	float4				sun;			// xyz world direction toward the sun; w tan of the sun disc's radius
	uint4				scene;			// x static instances, y static texture base, z RT_VIEW_*, w frame index
	float4				frame;			// xy the projection jitter in render pixels (this frame's textures show a
										// point that far from its unjittered projection), z the alpha-test reference,
										// w the depth below which the first-person HUD is drawn (r2_hud_depth_limit)
	uint4				veg;			// the vegetation tables (da_veg_rt_tables): x bindless slot (~0 none), y the
										// season block's first float4, z a species' season rows | its profile rows << 16,
										// w the snow on the branches (float bits)
	float4				hud;			// the first-person projection's pos_decompress (its own field of view)
};

// ---- depth and positions ---------------------------------------------------------------------

float rt_linear_z( float depth, RtView v )
{
	return v.proj.y / ( depth - v.proj.x );
}

bool rt_is_sky( float depth )
{
	return depth >= 0.999999f;
}

float3 rt_view_pos( float2 pixel_center, float z, RtView v )
{
	return float3( z * ( pixel_center * v.pos_decompress.zw - v.pos_decompress.xy ), z );
}

float3 rt_to_world( float3 p_view, RtView v )
{
	return mul( float4( p_view, 1.0f ), v.inv_view ).xyz;
}

float3 rt_dir_to_world( float3 d_view, RtView v )
{
	return mul( d_view, (float3x3)v.inv_view );
}

float3 rt_dir_to_view( float3 d_world, RtView v )
{
	return mul( d_world, (float3x3)v.view );
}

// Screen position of a world point through an unjittered view-projection; w = clip w (view z).
float3 rt_project( float3 p_world, row_major float4x4 m )
{
	const float4 c = mul( float4( p_world, 1.0f ), m );
	const float2 ndc = c.xy / max( c.w, 1e-5f );
	return float3( ndc * float2( 0.5f, -0.5f ) + 0.5f, c.w );
}

// Metres one render pixel spans at view depth z.
float rt_pixel_size( float z, RtView v )
{
	return 2.0f * v.proj.z * z * v.size.w;
}

// ---- the G-buffer ----------------------------------------------------------------------------

struct RtSurface
{
	float3	n_view;
	float	z;			// view z the G-buffer stored (fp16)
	float	hemi;
	float	ground;
};

RtSurface rt_surface( Texture2D<float4> position, Texture2D<float4> normal, int2 pixel, RtView v )
{
	RtSurface s;
	const float4 p = position.Load( int3( pixel, 0 ) );
	[branch] if ( v.scene.z & RT_VIEW_GBUFFER_PACKED )
	{
		s.n_view = gbuf_unpack_normal( p.xy );
		s.z = p.z;
		s.hemi = gbuf_unpack_hemi( p.w );
		s.ground = gbuf_unpack_ground( p.w );
	}
	else
	{
		const float4 n = normal.Load( int3( pixel, 0 ) );
		s.n_view = n.xyz;
		s.z = p.z;
		s.hemi = n.w;
		s.ground = p.w < 0.0f ? 1.0f : 0.0f;
	}
	s.n_view = normalize( s.n_view );
	return s;
}

// First-person hands and items are drawn with their own projection into the top slice of the depth range (the HUD
// viewport ends at r2_hud_depth_limit): their depth does not sit on the view ray the main projection describes, their
// G-buffer z is the true one. The same test the light volumes make (da_hud_light.h da_hud_pixel).
bool rt_is_hud( float depth, RtView v )
{
	return depth < v.frame.w;
}

#ifdef GRIZZLY_VULKAN
// The filters' guide (rt_guide.hlsl), one texel a render pixel written once a frame: x the linear view z as
// rt_linear_z gives it (exact), negated on the first-person hands, 0 on the sky; y the view normal, octahedral (16 and
// 15 bits: within 2e-4 radians, far below what the filters' normal powers can tell), and bit 31 a foliage pixel.
struct RtGuide
{
	float3	n_view;
	float	z;
	bool	sky;
	bool	hud;
	bool	foliage;
};

uint2 rt_guide_pack( float depth, float3 n_view, bool foliage, RtView v )
{
	[branch] if ( rt_is_sky( depth ) )
		return uint2( 0u, 0u );
	const float z = rt_linear_z( depth, v );
	float3 n = n_view / ( abs( n_view.x ) + abs( n_view.y ) + abs( n_view.z ) + 1e-12f );
	float2 e = n.xy;
	[flatten] if ( n.z < 0.0f )
		e = ( 1.0f - abs( n.yx ) ) * select( n.xy >= 0.0f, float2( 1.0f, 1.0f ), float2( -1.0f, -1.0f ) );
	const int2 q = int2( round( clamp( e, -1.0f, 1.0f ) * float2( 32767.0f, 16383.0f ) ) );
	return uint2( asuint( rt_is_hud( depth, v ) ? -z : z ),
		( uint( q.x ) & 0xFFFFu ) | ( ( uint( q.y ) & 0x7FFFu ) << 16 ) | ( foliage ? 0x80000000u : 0u ) );
}

RtGuide rt_guide( Texture2D<uint2> guide, int2 pixel )
{
	const uint2 g = guide.Load( int3( pixel, 0 ) );
	RtGuide r;
	const float z = asfloat( g.x );
	r.sky = g.x == 0u;
	r.hud = z < 0.0f;
	r.z = abs( z );
	r.foliage = ( g.y & 0x80000000u ) != 0u;
	const float2 e = float2( int2( g.y << 16, g.y << 1 ) >> int2( 16, 17 ) ) / float2( 32767.0f, 16383.0f );
	float3 n = float3( e, 1.0f - abs( e.x ) - abs( e.y ) );
	const float t = saturate( -n.z );
	n.xy += select( n.xy >= 0.0f, float2( -t, -t ), float2( t, t ) );
	r.n_view = normalize( n );
	return r;
}
#endif

// Where a first-person pixel is in the world: the G-buffer's view z through the first-person projection (da_hud_light.h
// da_hud_position) and the camera's frame. The hands and what they hold are not in the rays' scene; rays leave them
// from here into the world around the player.
float3 rt_hud_world( float2 pixel_center, float z_gbuffer, RtView v )
{
	return rt_to_world( float3( z_gbuffer * ( pixel_center * v.hud.zw - v.hud.xy ), z_gbuffer ), v );
}

// ---- directions and noise --------------------------------------------------------------------

float2 rt_oct_wrap( float2 v )
{
	return ( 1.0f - abs( v.yx ) ) * select( v >= 0.0f, float2( 1.0f, 1.0f ), float2( -1.0f, -1.0f ) );
}

float2 rt_oct_encode( float3 n )
{
	n /= abs( n.x ) + abs( n.y ) + abs( n.z );
	n.xy = n.z >= 0.0f ? n.xy : rt_oct_wrap( n.xy );
	return n.xy;
}

float3 rt_oct_decode( float2 f )
{
	float3 n = float3( f.x, f.y, 1.0f - abs( f.x ) - abs( f.y ) );
	const float t = saturate( -n.z );
	n.xy += select( n.xy >= 0.0f, float2( -t, -t ), float2( t, t ) );
	return normalize( n );
}

// Interleaved gradient noise (Jimenez 2014) on a pixel, stepped per frame by the R2 sequence.
float rt_ign( float2 pixel )
{
	return frac( 52.9829189f * frac( dot( pixel, float2( 0.06711056f, 0.00583715f ) ) ) );
}

float2 rt_noise2( uint2 pixel, uint frame )
{
	const float2 r2 = frac( float2( 0.7548776662f, 0.5698402910f ) * float( frame & 1023u ) );
	return frac( float2( rt_ign( float2( pixel ) ), rt_ign( float2( pixel.yx ) + 17.0f ) ) + r2 );
}

void rt_basis( float3 n, out float3 t, out float3 b )
{
	const float s = n.z >= 0.0f ? 1.0f : -1.0f;
	const float a = -1.0f / ( s + n.z );
	const float c = n.x * n.y * a;
	t = float3( 1.0f + s * n.x * n.x * a, s * c, -s * n.x );
	b = float3( c, s + n.y * n.y * a, -n.y );
}

float3 rt_cosine_dir( float3 n, float2 u )
{
	float3 t, b;
	rt_basis( n, t, b );
	const float r = sqrt( u.x );
	const float phi = 6.28318530718f * u.y;
	return normalize( t * ( r * cos( phi ) ) + b * ( r * sin( phi ) ) + n * sqrt( max( 1.0f - u.x, 0.0f ) ) );
}

// A direction inside a cone of half-angle tangent tan_r around d.
float3 rt_cone_dir( float3 d, float tan_r, float2 u )
{
	float3 t, b;
	rt_basis( d, t, b );
	const float r = tan_r * sqrt( u.x );
	const float phi = 6.28318530718f * u.y;
	return normalize( d + t * ( r * cos( phi ) ) + b * ( r * sin( phi ) ) );
}

#endif	//	rt_common_hlsli_included
