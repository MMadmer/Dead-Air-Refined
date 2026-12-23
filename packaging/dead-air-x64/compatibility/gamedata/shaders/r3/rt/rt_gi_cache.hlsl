#pragma hlsl 2021
// The world cache of the traced light (rt_cache.hlsli, raytracing.md 3.15): the mean of what the frame added to every cell
// into its resolved light, or every cell cleared (a new cache, a new scene). A cell written this frame takes the mean by its
// share of the samples - a running mean of RT_CACHE_HISTORY of them, so a ray now and then is averaged over many frames and
// the screen's pixels follow a change of light at blend.x a frame - and is free to be taken again; a key new to the cell takes it
// whole; an unwritten cell ages and is let go after its life.

#include "rt_cache.hlsli"

cbuffer rt_cache_constants : register( b0 )
{
	uint4	cache;		// x cells, y clear them all (0/1)
	float4	blend;		// x the most of a settled cell a frame replaces, y frames an unwritten cell lives
};

[numthreads( 64, 1, 1 )]
void main( uint3 id : SV_DispatchThreadID )
{
	if ( id.x >= cache.x )
		return;
	const uint offset = id.x * RT_CACHE_STRIDE;
	[branch] if ( cache.y != 0u )
	{
		rt_cache_store( offset, 0u );
		rt_cache_store( offset + 16u, 0u );
		return;
	}
	const uint4 frame = rt_cache_load( offset );
	uint4 r = rt_cache_load( offset + 16u );
	[branch] if ( frame.x != 0u )
	{
		const uint added = max( r.w, 1u );
		const float3 c = float3( frame.yzw ) / ( RT_CACHE_UNIT * float( added ) );
		float3 res = c;
		uint held = 0u;
		[branch] if ( rt_cache_holds( r, frame.x ) )
		{
			held = rt_cache_held( r );
			const float share = float( added ) / float( held + added );
			res = lerp( float3( f16tof32( r.x ), f16tof32( r.x >> 16 ), f16tof32( r.y ) ), c,
				held >= RT_CACHE_HISTORY ? min( share, blend.x ) : share );
		}
		held = min( held + added, RT_CACHE_HISTORY );
		rt_cache_store( offset, 0u );
		rt_cache_store( offset + 16u, uint4( f32tof16( res.r ) | ( f32tof16( res.g ) << 16 ), f32tof16( res.b ) | RT_CACHE_VALID | ( held << 26 ), frame.x, 0u ) );
		return;
	}
	[branch] if ( r.y & RT_CACHE_VALID )
	{
		const uint age = rt_cache_age( r ) + 1u;
		r.y = age > uint( blend.y ) ? 0u : ( ( r.y & ~( 0x1FFu << 17 ) ) | ( min( age, 0x1FFu ) << 17 ) );
		if ( !( r.y & RT_CACHE_VALID ) )
			r.z = 0u;
		rt_cache_store( offset + 16u, r );
	}
}
