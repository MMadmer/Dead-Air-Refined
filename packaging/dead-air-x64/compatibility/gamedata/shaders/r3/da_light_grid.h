#pragma hlsl 2021
#ifndef DA_LIGHT_GRID_H
#define DA_LIGHT_GRID_H

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The world light grid (da_light_grid.cpp; docs/dead-air/LIGHT_VOLUMES.md, section 8): the lamps round the camera, the
// strongest first, and two nested levels of 32 x 16 x 32 cells round it, of 2 m and of 8 m, each cell a mask of the lamps
// that reach it (da_light_grid.cs). A point of the world takes its lamps by walking its cell's mask:
//
//	DaLightWalk w = da_light_walk( da_grid_cell( p, inner, outer ) );
//	uint i;
//	while ( da_light_next( w, i ) ) { const DaGridLight L = s_da_lights[ i ]; ... }
//
// The layout and the cell's index are light_grid's (da_light_grid_math.h): change both or neither. A pass without the
// engine's constants (the traced rays') defines DA_LIGHT_GRID_NATIVE and gets the buffers at t14 and t15; it passes the
// levels and the falloff itself.

#ifdef DA_LIGHT_GRID_NATIVE
#define DA_LIGHT_FALLOFF_PASSED
#endif
#include "da_light_falloff.h"
#include "da_torch_beam.h"

#define DA_GRID_X		32u
#define DA_GRID_Y		16u
#define DA_GRID_Z		32u
#define DA_GRID_CELLS	( DA_GRID_X * DA_GRID_Y * DA_GRID_Z )
#define DA_GRID_NONE	0xFFFFFFFFu
#define DA_GRID_WORDS	8u

// DaGridLight.info.x
#define DA_LIGHT_SPOT		1u
#define DA_LIGHT_CARRIED	2u		// the player's own, held at the camera
#define DA_LIGHT_BEAM		4u		// a torch's computed beam (da_torch_beam.h), the wide one with the next
#define DA_LIGHT_BEAM_WIDE	8u
#define DA_LIGHT_SEEN		16u		// the camera sees what it lights: the only ones a pass without shadows takes
#define DA_LIGHT_CHANGED	32u		// moved, turned, lit or recoloured since the frame before

struct DaGridLight
{
	float4	pos;	// world, 1 / range^2
	float4	color;	// rgb
	float4	dir;	// of a spot, the cosine of its half cone
	uint4	info;	// flags; in the air (da_air_lamps.h, floats): the gain per metre of view depth, 1 / its reach there^2; the reach of its fixture, m
};

#ifdef DA_LIGHT_GRID_NATIVE
StructuredBuffer<DaGridLight>	s_da_lights		: register( t14 );
StructuredBuffer<uint4>			s_da_light_grid	: register( t15 );
#else
StructuredBuffer<DaGridLight>	s_da_lights;
#ifndef DA_LIGHT_GRID_OUTPUT
StructuredBuffer<uint4>			s_da_light_grid;	// two a cell
#endif
uniform float4 da_light_grid;		// x: the lamps
uniform float4 da_light_grid_inner;	// a level's first corner, 1 / the cell's size
uniform float4 da_light_grid_outer;
#endif

// The cell that holds p, the inner level's where it has one; DA_GRID_NONE outside both.
uint da_grid_cell( float3 p, float4 inner, float4 outer )
{
	const float3 n = float3( DA_GRID_X, DA_GRID_Y, DA_GRID_Z );
	float3 c = ( p - inner.xyz ) * inner.w;
	uint first = 0u;
	[branch] if ( any( c < 0.0f ) || any( c >= n ) )
	{
		c = ( p - outer.xyz ) * outer.w;
		first = DA_GRID_CELLS;
		[branch] if ( any( c < 0.0f ) || any( c >= n ) )
			return DA_GRID_NONE;
	}
	const uint3 i = uint3( c );
	return first + i.x + DA_GRID_X * ( i.y + DA_GRID_Y * i.z );
}

#ifndef DA_LIGHT_GRID_OUTPUT
struct DaLightWalk
{
	uint	mask[ DA_GRID_WORDS ];
	uint	word;
	uint	bits;
};

DaLightWalk da_light_walk( uint cell )
{
	DaLightWalk w = (DaLightWalk)0;
	[branch] if ( cell != DA_GRID_NONE )
	{
		const uint4 lo = s_da_light_grid[ cell * 2u ], hi = s_da_light_grid[ cell * 2u + 1u ];
		w.mask[ 0 ] = lo.x; w.mask[ 1 ] = lo.y; w.mask[ 2 ] = lo.z; w.mask[ 3 ] = lo.w;
		w.mask[ 4 ] = hi.x; w.mask[ 5 ] = hi.y; w.mask[ 6 ] = hi.z; w.mask[ 7 ] = hi.w;
	}
	w.bits = w.mask[ 0 ];
	return w;
}

// The lamps of either of two cells: a stretch between two points.
DaLightWalk da_light_walk( uint cell0, uint cell1 )
{
	DaLightWalk w = da_light_walk( cell0 );
	[branch] if ( cell1 != cell0 )
	{
		const DaLightWalk v = da_light_walk( cell1 );
		[unroll] for ( uint i = 0u; i < DA_GRID_WORDS; ++i )
			w.mask[ i ] |= v.mask[ i ];
		w.bits = w.mask[ 0 ];
	}
	return w;
}

// The cell's next lamp, the strongest first; false when there are no more.
bool da_light_next( inout DaLightWalk w, out uint light )
{
	light = 0u;
	[loop] while ( w.bits == 0u )
	{
		if ( ++w.word >= DA_GRID_WORDS )
			return false;
		w.bits = w.mask[ w.word ];
	}
	light = w.word * 32u + firstbitlow( w.bits );
	w.bits &= w.bits - 1u;
	return true;
}
#endif

// The share of a lamp's light at a point `to_lamp` from it, as the light volumes give it to a surface (lmodel.h
// plight_local, da_light_volume.ps): the falloff, a torch's beam, another spot's cone with a soft rim in place of its
// projector. The cosine is the caller's.
float da_grid_light_at( DaGridLight L, float3 to_lamp, float4 falloff )
{
	const float d2 = dot( to_lamp, to_lamp );
	const float x2 = d2 * L.pos.w;
	[branch] if ( x2 >= 1.0f )
		return 0.0f;
	float k = da_light_att_of( x2, saturate( 1.0f - x2 ), falloff );
	[branch] if ( L.info.x & DA_LIGHT_SPOT )
	{
		const float axial = dot( -to_lamp, L.dir.xyz );
		[branch] if ( L.info.x & DA_LIGHT_BEAM )
			k *= axial > 0.0f ? da_torch_beam( ( L.info.x & DA_LIGHT_BEAM_WIDE ) != 0u, d2, axial, L.dir.w ) : 0.0f;
		else
			k *= saturate( ( axial * rsqrt( max( d2, 1e-6f ) ) - L.dir.w ) / max( 0.15f * ( 1.0f - L.dir.w ), 1e-3f ) );
	}
	return k;
}

#endif // DA_LIGHT_GRID_H
