#pragma hlsl 2021
#include "common.h"
#define DA_LIGHT_GRID_OUTPUT
#include "da_light_grid.h"

// The lamps of every cell of the world light grid (da_light_grid.h): a lamp's sphere against the cell's box, a spot's cone
// against the sphere about the box. light_grid::reaches (da_light_grid_math.h) is the same test for the engine's own check:
// change both or neither.

RWStructuredBuffer<uint4> u_light_grid : register( u0 );

bool da_grid_reaches( DaGridLight L, float3 corner, float size )
{
	const float3 d = max( max( corner - L.pos.xyz, L.pos.xyz - corner - size ), 0.0f );
	[branch] if ( dot( d, d ) * L.pos.w >= 1.0f )
		return false;
	[branch] if ( !( L.info.x & DA_LIGHT_SPOT ) || L.dir.w <= 0.0f )
		return true;
	const float radius = 0.8661f * size;
	const float3 v = corner + 0.5f * size - L.pos.xyz;
	const float along = dot( v, L.dir.xyz );
	const float aside = sqrt( max( dot( v, v ) - along * along, 0.0f ) );
	const float sine = sqrt( max( 1.0f - L.dir.w * L.dir.w, 0.0f ) );
	return along >= -radius && aside * L.dir.w - along * sine <= radius;
}

// The outer level's cells follow the inner's in z.
[numthreads( 8, 4, 8 )]
void main( uint3 id : SV_DispatchThreadID )
{
	const bool outer = id.z >= DA_GRID_Z;
	const uint3 c = uint3( id.xy, outer ? id.z - DA_GRID_Z : id.z );
	const float4 level = outer ? da_light_grid_outer : da_light_grid_inner;
	const float size = 1.0f / level.w;
	const float3 corner = level.xyz + float3( c ) * size;

	uint mask[ DA_GRID_WORDS ];
	{
		[unroll] for ( uint w = 0u; w < DA_GRID_WORDS; ++w )
			mask[ w ] = 0u;
	}
	const uint count = uint( da_light_grid.x );
	[loop] for ( uint i = 0u; i < count; ++i )
	{
		[branch] if ( da_grid_reaches( s_da_lights[ i ], corner, size ) )
			mask[ i >> 5 ] |= 1u << ( i & 31u );
	}
	const uint cell = ( outer ? DA_GRID_CELLS : 0u ) + c.x + DA_GRID_X * ( c.y + DA_GRID_Y * c.z );
	u_light_grid[ cell * 2u ] = uint4( mask[ 0 ], mask[ 1 ], mask[ 2 ], mask[ 3 ] );
	u_light_grid[ cell * 2u + 1u ] = uint4( mask[ 4 ], mask[ 5 ], mask[ 6 ], mask[ 7 ] );
}
