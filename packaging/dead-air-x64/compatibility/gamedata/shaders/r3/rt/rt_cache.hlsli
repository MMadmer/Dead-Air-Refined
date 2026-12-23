#pragma hlsl 2021
#ifndef	rt_cache_hlsli_included
#define	rt_cache_hlsli_included

// The world cache of the traced light (raytracing.md 3.15): the bounced light that arrives at the surfaces, kept by world
// position and facing, for the rays' hits - a hit adds the light the cache holds there to what lights it, and the light
// bounces again. A hashed grid of cells whose size grows with the distance to the camera; a key has two cells, its own and
// the one beside it.
//
// Two write it: the pixels of the screen their settled light (rt_gi_temporal.hlsl), and the hits the screen does not show
// a ray's of their own (rt_gi.hlsl), so what lies behind the camera is lit by what is there and not by what was looked at.
// They add their light, by its weight, to their key's cell in integers, and the resolve (rt_gi_cache.hlsl) takes the mean
// into the light the cell holds. A cell belongs to one key a frame: the first sample takes it by a compare-exchange, and
// what it answers is final, so every sample of a key ends in the same cell. A key keeps its cell while it is written: another
// key takes only a free cell or one unwritten for RT_CACHE_STALE frames. tools/qa/render/radiance_cache.py plays the same
// steps in every order.
//
// The includer binds the cache as the pass's raw output (its address in the push constants) to read it; a pass that adds to
// it defines RT_CACHE_OUTPUT, the register the cache is bound to as well.

#include "rt_common.hlsli"

uint4 rt_cache_load( uint offset ) { return vk::RawBufferLoad<uint4>( rt_addresses.raw_output + offset, 16 ); }
void rt_cache_store( uint offset, uint4 v ) { vk::RawBufferStore<uint4>( rt_addresses.raw_output + offset, v, 16 ); }

// Cells (a power of two; kRtGiCacheCells), bytes a cell: the key the frame's samples took it for (0: none), the sums of
// their light (r, g, b); then the resolved light (rg, b | valid | age << 17 | samples it holds << 26, its key) and the weight
// of what the sums hold.
#define RT_CACHE_CELLS		( 1u << 19 )
#define RT_CACHE_STRIDE		32u
// The resolved light holds a value (rt_gi_cache.hlsl).
#define RT_CACHE_VALID		0x10000u
// Frames a cell stays its key's without a sample before another key may take it.
#define RT_CACHE_STALE		60u
// The samples a cell's light is the mean of at most: the running mean's memory.
#define RT_CACHE_HISTORY	63u
// What a pixel's settled light - the mean of its history and its neighbourhood - counts for against the light of one ray.
#define RT_CACHE_SETTLED	8u
// The pixels a surface filling a cell adds in a frame at most, on average; a unit of light in the sums and the most one
// sample brings: four times as many pixels still fit 32 bits.
#define RT_CACHE_SAMPLES	64.0f
#define RT_CACHE_UNIT		8192.0f
#define RT_CACHE_LIGHT_MAX	255.0f

uint rt_cache_hash( uint x )
{
	// PCG's output permutation (O'Neill 2014).
	const uint s = x * 747796405u + 2891336453u;
	const uint w = ( ( s >> ( ( s >> 28u ) + 4u ) ) ^ s ) * 277803737u;
	return ( w >> 22u ) ^ w;
}

// The cells' level at a point: their size is 25 cm within 16 m of the camera and doubles with every doubling of the distance.
uint rt_cache_level( float3 p, float3 camera )
{
	const float d = max( length( p - camera ), 1.0f );
	return min( uint( max( floor( log2( d / 16.0f ) ) + 1.0f, 0.0f ) ), 7u );
}

float rt_cache_size( uint level ) { return 0.25f * float( 1u << level ); }

// The key of the cell a surface point falls in, never 0 (an empty cell): its position on the grid of its level, the axis
// its normal faces most.
uint rt_cache_key( float3 p, float3 n, float3 camera )
{
	const uint level = rt_cache_level( p, camera );
	const float size = rt_cache_size( level );
	const float3 a = abs( n );
	const uint facing = a.x >= a.y && a.x >= a.z ? ( n.x >= 0.0f ? 0u : 1u ) :
		( a.y >= a.z ? ( n.y >= 0.0f ? 2u : 3u ) : ( n.z >= 0.0f ? 4u : 5u ) );
	// Off the surface by a share of the cell, so the two faces of a thin wall fall in cells of their own.
	const int3 c = int3( floor( ( p + n * ( 0.25f * size ) ) / size ) );
	uint h = rt_cache_hash( asuint( c.x ) + level * 0x9E3779B9u );
	h = rt_cache_hash( h ^ asuint( c.y ) );
	h = rt_cache_hash( h ^ asuint( c.z ) );
	h = rt_cache_hash( h ^ ( facing + 7u ) );
	return max( h, 1u );
}

uint rt_cache_offset( uint key ) { return ( key & ( RT_CACHE_CELLS - 1u ) ) * RT_CACHE_STRIDE; }

bool rt_cache_holds( uint4 resolved, uint key ) { return resolved.z == key && ( resolved.y & RT_CACHE_VALID ); }

// The frames a cell is unwritten, and the samples its light is the mean of.
uint rt_cache_age( uint4 resolved ) { return ( resolved.y >> 17 ) & 0x1FFu; }
uint rt_cache_held( uint4 resolved ) { return resolved.y >> 26; }

// The light the cache holds at a point (rgb; a 0 when none). A cell met by a few rays yet gives a share of it: one bright
// ray would light the room for a moment.
float4 rt_cache_read( float3 p, float3 n, float3 camera )
{
	const uint key = rt_cache_key( p, n, camera );
	const uint offset = rt_cache_offset( key );
	uint4 r = rt_cache_load( offset + 16u );
	[branch] if ( !rt_cache_holds( r, key ) )
	{
		r = rt_cache_load( ( offset ^ RT_CACHE_STRIDE ) + 16u );
		[branch] if ( !rt_cache_holds( r, key ) )
			return 0.0f;
	}
	const float known = min( float( rt_cache_held( r ) ) / float( RT_CACHE_SETTLED ), 1.0f );
	return float4( float3( f16tof32( r.x ), f16tof32( r.x >> 16 ), f16tof32( r.y ) ) * known, 1.0f );
}

#ifdef RT_CACHE_OUTPUT
RWByteAddressBuffer	rt_cache_cells	: register( RT_CACHE_OUTPUT );

// A cell another key may take: free, or unwritten for RT_CACHE_STALE frames.
bool rt_cache_free( uint4 resolved ) { return !( resolved.y & RT_CACHE_VALID ) || rt_cache_age( resolved ) > RT_CACHE_STALE; }

// The cell is this frame's of the key.
bool rt_cache_claim( uint offset, uint key )
{
	uint owner;
	rt_cache_cells.InterlockedCompareExchange( offset, 0u, key, owner );
	return owner == 0u || owner == key;
}

// Light into its key's cell: the one that holds the key's light, else a free one of its two; a key that finds neither adds
// nothing this frame. (The resolved halves do not change while the samples are added.)
void rt_cache_add( float3 p, float3 n, float3 camera, float3 light, uint weight )
{
	const uint key = rt_cache_key( p, n, camera );
	const uint own = rt_cache_offset( key ), beside = own ^ RT_CACHE_STRIDE;
	const uint4 r0 = rt_cache_cells.Load4( own + 16u ), r1 = rt_cache_cells.Load4( beside + 16u );
	const bool first = r0.z == key || ( r1.z != key && rt_cache_free( r0 ) );
	const bool second = r1.z == key || rt_cache_free( r1 );
	uint offset = own;
	[branch] if ( !first || !rt_cache_claim( own, key ) )
	{
		[branch] if ( !second || !rt_cache_claim( beside, key ) )
			return;
		offset = beside;
	}
	const uint3 c = uint3( min( max( light, 0.0f ), RT_CACHE_LIGHT_MAX ) * ( RT_CACHE_UNIT * float( weight ) ) + 0.5f );
	rt_cache_cells.InterlockedAdd( offset + 4u, c.r );
	rt_cache_cells.InterlockedAdd( offset + 8u, c.g );
	rt_cache_cells.InterlockedAdd( offset + 12u, c.b );
	rt_cache_cells.InterlockedAdd( offset + 28u, weight );
}
#endif

#endif	//	rt_cache_hlsli_included
