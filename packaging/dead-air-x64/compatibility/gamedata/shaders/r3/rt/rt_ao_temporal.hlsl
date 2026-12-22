#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The occlusion traced on one pixel of each 2x2 block a frame (rt_ao.hlsl RT_AO_INTERLEAVED), rebuilt at full
// resolution and accumulated over frames (raytracing.md 3.6), as the global illumination is (rt_gi_temporal.hlsl). Vulkan only.
//
// Every render pixel takes this frame's samples of the 3x3 traced blocks around it, weighted by distance, depth and
// normal, and only samples of its own surface class (foliage or not, rt_guide.hlsl) while it has any: a blade's ray,
// darkened by its own tuft, darkens that blade and not the ground at its foot. The history follows the surface (the
// motion vectors where drawn, else the camera's own motion through the depth), tap by tap only where it saw the same
// surface of the same class, so a ground pixel a blade has just left starts from the ground's samples. The history is
// clipped to the range of the pixel's compatible samples, widened as rt_temporal.hlsl widens it, and only where two or
// more give a range: one sample alone is no range to force the history into. A pixel without a compatible sample keeps
// its history unclipped, or without one takes the median of the samples around it (no single outlier decides it).
//
// The 6x6 trace texels an 8x8 group reads are loaded once into group memory with their surfaces.
//
// History texel: x visibility, y frames accumulated, z the view z it was written for, w 1 on foliage.

#include "rt_common.hlsli"

cbuffer rt_ao_temporal_constants : register( b0 )
{
	RtView	view;
	float4	temporal;	// x trace width, y trace height, w frame cap
	float4	temporal2;	// x least alpha, y clip widening
};

Texture2D<float2>	at_raw			: register( t0 );	// visibility, view z of the traced pixel
Texture2D<float4>	at_history		: register( t1 );
Texture2D<float2>	at_velocity		: register( t2 );
Texture2D<uint2>	at_guide		: register( t3 );	// rt_guide.hlsl

RWTexture2D<float4>	at_out			: register( u0 );
RWTexture2D<float2>	at_ao			: register( u1 );

// The render pixel a trace texel took this frame (rt_ao.hlsl).
uint2 at_trace_pixel( uint2 t )
{
	const uint f = view.scene.w & 3u;
	const uint2 offset = uint2( f & 1u, ( ( f >> 1 ) ^ f ) & 1u );
	return min( t * 2u + offset, uint2( view.size.xy ) - 1u );
}

void at_write( uint2 pixel, float4 history, float z )
{
	at_out[ pixel ] = history;
	at_ao[ pixel ] = float2( z, history.x );
}

// The group's trace texels: visibility, the traced pixel's view z (negative: sky or hands, never a sample), its view
// normal, its class.
#define AT_TILE 6
groupshared float	at_tile_v[ AT_TILE * AT_TILE ];
groupshared float	at_tile_z[ AT_TILE * AT_TILE ];
groupshared float3	at_tile_n[ AT_TILE * AT_TILE ];
groupshared uint	at_tile_f[ AT_TILE * AT_TILE ];

[numthreads( 8, 8, 1 )]
void main( uint3 id : SV_DispatchThreadID, uint3 gid : SV_GroupID, uint gi : SV_GroupIndex )
{
	const int2 last = int2( temporal.xy ) - 1;
	const int2 tile0 = int2( gid.xy ) * 4 - 1;
	[branch] if ( gi < AT_TILE * AT_TILE )
	{
		const int2 t = clamp( tile0 + int2( gi % AT_TILE, gi / AT_TILE ), int2( 0, 0 ), last );
		const uint2 sp = at_trace_pixel( uint2( t ) );
		const RtGuide gs = rt_guide( at_guide, int2( sp ) );
		at_tile_v[ gi ] = at_raw.Load( int3( t, 0 ) ).x;
		at_tile_z[ gi ] = gs.sky || gs.hud ? -1.0f : gs.z;
		at_tile_n[ gi ] = gs.n_view;
		at_tile_f[ gi ] = ( gs.foliage ? 1u : 0u ) | ( sp.x << 1 ) | ( sp.y << 16 );
	}
	GroupMemoryBarrierWithGroupSync();
	if ( any( float2( id.xy ) >= view.size.xy ) )
		return;
	const RtGuide g = rt_guide( at_guide, int2( id.xy ) );
	[branch] if ( g.sky )
	{
		at_write( id.xy, float4( 1.0f, 0.0f, view.proj.w, 0.0f ), view.proj.w );
		return;
	}
	const float z = g.z;
	// The hands are not traced (rt_ao.hlsl writes them unoccluded).
	[branch] if ( g.hud )
	{
		at_write( id.xy, float4( 1.0f, 0.0f, z, 0.0f ), z );
		return;
	}
	const float cls = g.foliage ? 1.0f : 0.0f;
	const uint fcls = g.foliage ? 1u : 0u;

	// This frame's samples of the pixel's class: with the normals, and without them where the normals turn from pixel to
	// pixel (leaves, blades); the range of every depth-compatible one.
	const int2 centre = int2( id.xy / 2u ) - tile0;
	const float ztol = 1.0f / ( 0.03f * z + 0.05f );
	float sum = 0.0f, weight = 0.0f, lsum = 0.0f, lweight = 0.0f;
	float lo = 1.0f, hi = 0.0f, count = 0.0f;
	[unroll] for ( int dy = -1; dy <= 1; ++dy )
	{
		[unroll] for ( int dx = -1; dx <= 1; ++dx )
		{
			const uint k = uint( centre.y + dy ) * AT_TILE + uint( centre.x + dx );
			const float zs = at_tile_z[ k ];
			const uint f = at_tile_f[ k ];
			[branch] if ( zs < 0.0f || ( f & 1u ) != fcls )
				continue;
			const float v = at_tile_v[ k ];
			const float2 d = float2( ( f >> 1 ) & 0x7FFFu, f >> 16 ) - float2( id.xy );
			const float wl = exp( -0.35f * dot( d, d ) ) * saturate( 1.0f - abs( zs - z ) * ztol );
			const float nd = saturate( dot( at_tile_n[ k ], g.n_view ) );
			const float n2 = nd * nd, n4 = n2 * n2;
			const float w = wl * n4 * n4;
			sum += v * w;
			weight += w;
			lsum += v * wl;
			lweight += wl;
			[flatten] if ( wl > 1e-3f )
			{
				lo = min( lo, v );
				hi = max( hi, v );
				count += 1.0f;
			}
		}
	}
	[flatten] if ( weight <= 1e-3f )
	{
		sum = lsum;
		weight = lweight;
	}
	const bool fresh = weight > 1e-3f;
	const float mean = fresh ? sum / weight : 1.0f;

	// The history where the surface was, of the same class.
	float4 history = 0.0f;
	float hw = 0.0f;
	[branch] if ( view.scene.z & RT_VIEW_HISTORY_VALID )
	{
		const float2 pixel_center = float2( id.xy ) + 0.5f;
		const float3 prev = rt_project( rt_to_world( rt_view_pos( pixel_center, z, view ), view ), view.vp_prev );
		float2 prev_uv = prev.xy;
		[branch] if ( view.scene.z & RT_VIEW_VELOCITY )
		{
			const float2 v = at_velocity.Load( int3( id.xy, 0 ) );
			prev_uv = pixel_center * view.size.zw - float2( v.x, -v.y ) * 0.5f;
		}
		const float2 tp = prev_uv * view.size.xy - 0.5f;
		const int2 base = int2( floor( tp ) );
		const float2 f = tp - float2( base );
		float4 hsum = 0.0f;
		[unroll] for ( int k = 0; k < 4; ++k )
		{
			const int2 o = int2( k & 1, k >> 1 );
			const int2 p = base + o;
			if ( any( p < 0 ) || any( p >= int2( view.size.xy ) ) )
				continue;
			const float4 h = at_history.Load( int3( p, 0 ) );
			const float wb = ( o.x ? f.x : 1.0f - f.x ) * ( o.y ? f.y : 1.0f - f.y );
			const float w = abs( h.z - prev.z ) < 0.05f + 0.03f * prev.z && h.y > 0.5f && h.w == cls ? wb : 0.0f;
			hsum += h * w;
			hw += w;
		}
		[branch] if ( hw > 0.05f )
			history = hsum / hw;
	}
	const bool held = hw > 0.05f;

	float4 result;
	[branch] if ( fresh && held )
	{
		const float n = min( history.y + 1.0f, temporal.w );
		const float alpha = max( 1.0f / n, temporal2.x );
		const float widen = temporal2.y * ( hi - lo ) + 0.02f;
		const float h = count >= 2.0f ? clamp( history.x, lo - widen, hi + widen ) : history.x;
		result = float4( lerp( h, mean, alpha ), n, z, cls );
	}
	else [branch] if ( fresh )
		result = float4( mean, 1.0f, z, cls );
	else [branch] if ( held )
		result = float4( history.x, history.y, z, cls );
	else
	{
		// The median of the world's samples around (each ranked by how many lie below and at it).
		float median = 1.0f;
		uint m = 0u;
		[loop] for ( uint a = 0u; a < 9u; ++a )
			m += at_tile_z[ uint( centre.y + int( a / 3u ) - 1 ) * AT_TILE + uint( centre.x + int( a % 3u ) - 1 ) ] >= 0.0f ? 1u : 0u;
		const uint rank = m / 2u;
		[loop] for ( uint i = 0u; i < 9u && m > 0u; ++i )
		{
			const uint ki = uint( centre.y + int( i / 3u ) - 1 ) * AT_TILE + uint( centre.x + int( i % 3u ) - 1 );
			[branch] if ( at_tile_z[ ki ] < 0.0f )
				continue;
			const float vi = at_tile_v[ ki ];
			uint below = 0u, equal = 0u;
			[loop] for ( uint j = 0u; j < 9u; ++j )
			{
				const uint kj = uint( centre.y + int( j / 3u ) - 1 ) * AT_TILE + uint( centre.x + int( j % 3u ) - 1 );
				[branch] if ( at_tile_z[ kj ] < 0.0f )
					continue;
				below += at_tile_v[ kj ] < vi ? 1u : 0u;
				equal += at_tile_v[ kj ] == vi ? 1u : 0u;
			}
			[branch] if ( below <= rank && rank < below + equal )
			{
				median = vi;
				break;
			}
		}
		result = float4( median, 0.0f, z, cls );
	}
	at_write( id.xy, result, z );
}
