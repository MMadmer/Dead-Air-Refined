#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The lamps in the air where their shadows are rays (raytracing.md 3.18; VOLUMETRIC_LIGHT.md, section 4): what the atlas
// batches do in da_froxel_lamps.cs, with no map to read. A froxel walks the world light grid at the two ends of its slice,
// takes the unshadowed light of every lamp there that the camera sees and that lights the air, draws one lamp by its share of it
// (a reservoir of one) and traces one ray to it: unbiased over the frames the volume's history averages.

#include "rt_geometry.hlsli"
#define DA_LIGHT_GRID_NATIVE
#include "da_light_grid.h"
#include "da_air_lamp.h"

cbuffer rt_air_constants : register( b0 )
{
	RtView	view;
	float4	da_froxel_grid;		// da_froxel.h
	float4	da_froxel_range;
	float4	da_froxel_ray;
	float4	falloff;			// da_light_falloff
	float4	inner;				// the light grid's levels
	float4	outer;
};
#define DA_FROXEL_PASSED
#define DA_FROXEL_NO_SAMPLE
#include "da_froxel.h"

// The lamps' volume: rgb the light, w the share of the frame's samples (da_froxel_lamps_begin.cs).
RWTexture3D<float4>	al_out	: register( u0 );

// The lamp's light at a point `to_lamp` from it, unshadowed: the falloff over its reach in the air, a torch's beam, the stock
// projector's picture for another spot.
float al_light( DaGridLight L, float3 to_lamp )
{
	const float d2 = dot( to_lamp, to_lamp );
	const float x2 = d2 * asfloat( L.info.z );
	float k = da_light_att_of( x2, saturate( 1.0f - x2 ), falloff );
	[branch] if ( L.info.x & DA_LIGHT_SPOT )
	{
		const float axial = dot( -to_lamp, L.dir.xyz );
		k *= ( L.info.x & DA_LIGHT_BEAM ) ? da_torch_beam( ( L.info.x & DA_LIGHT_BEAM_WIDE ) != 0u, d2, axial, L.dir.w ) :
			da_air_spot_picture( axial * rsqrt( max( d2, 1e-8f ) ), L.dir.w );
	}
	return k;
}

// Whether the point sees the lamp: the ray stops short of the lamp's own fixture.
bool al_visible( float3 p, DaGridLight L, float cone )
{
	const float3 to_lamp = L.pos.xyz - p;
	const float dist = length( to_lamp );
	const float reach = dist - asfloat( L.info.w );
	[branch] if ( reach <= 0.02f )
		return true;
	RayDesc ray;
	ray.Origin = p;
	ray.Direction = to_lamp / dist;
	ray.TMin = 0.0f;
	ray.TMax = reach;
	RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> q;
	q.TraceRayInline( rt_scene, RAY_FLAG_NONE, ( L.info.x & DA_LIGHT_CARRIED ) ? RT_RAYS_SHADOW_LAMP_CARRIED : RT_RAYS_SHADOW, ray );
	while ( q.Proceed() )
	{
		if ( q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE &&
			rt_alpha_solid( q.CandidateInstanceID(), q.CandidateInstanceIndex(), q.CandidateGeometryIndex(),
				q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics(), q.CandidateObjectToWorld3x4(), cone, view ) )
			q.CommitNonOpaqueTriangleHit();
	}
	return q.CommittedStatus() != COMMITTED_TRIANGLE_HIT;
}

[numthreads( 4, 4, 4 )]
void main( uint3 id : SV_DispatchThreadID )
{
	[branch] if ( any( id >= uint3( da_froxel_grid.xyz ) ) )
		return;
	const float4 air = al_out[ id ];
	[branch] if ( air.w <= 0.0f )
		return;
	const uint2 pixel = id.xy + id.z * uint2( 5u, 3u );
	const uint visit = view.scene.w >> 1;	// every other froxel a frame
	const float2 uv = ( float2( id.xy ) + da_sample2( pixel, visit, 0u, 1u, DA_STREAM_AIR ) ) / da_froxel_grid.xy;
	const float3 v = rt_dir_to_world( da_froxel_view( uv, 1.0f ), view );
	const float2 slice = float2( da_froxel_depth( float( id.z ) ), da_froxel_depth( float( id.z + 1u ) ) );
	const float u = da_sample1( pixel, visit, 0u, 1u, DA_STREAM_AIR );
	const float3 eye = view.camera.xyz;

	float pick = da_sample1( pixel, visit, 0u, 1u, DA_STREAM_AIR_LAMP );
	float total = 0.0f, chosen_w = 0.0f;
	float3 chosen_c = 0.0f, chosen_p = 0.0f;
	uint chosen = 0u;
	DaLightWalk walk = da_light_walk( da_grid_cell( eye + v * slice.x, inner, outer ), da_grid_cell( eye + v * slice.y, inner, outer ) );
	uint i;
	[loop] while ( da_light_next( walk, i ) )
	{
		const DaGridLight L = s_da_lights[ i ];
		const float gain = asfloat( L.info.y );
		[branch] if ( gain <= 0.0f || ( L.info.x & DA_LIGHT_SEEN ) == 0u )
			continue;
		const float3 lamp = L.pos.xyz - eye;
		float2 t = slice;
		[branch] if ( !da_air_reach( v, lamp, asfloat( L.info.z ), t ) )
			continue;
		[branch] if ( ( L.info.x & DA_LIGHT_SPOT ) != 0u && !da_air_cone( v, lamp, L.dir.xyz, L.dir.w, t ) )
			continue;
		const float3 p = v * lerp( t.x, t.y, u );
		const float3 c = L.color.rgb * ( gain * al_light( L, lamp - p ) * ( t.y - t.x ) / ( slice.y - slice.x ) );
		const float w = dot( c, DA_LUMINANCE );
		[branch] if ( w <= 0.0f )
			continue;
		total += w;
		const float share = w / total;
		[flatten] if ( pick < share )
		{
			chosen = i;
			chosen_c = c;
			chosen_w = w;
			chosen_p = eye + p;
			pick /= share;
		}
		else
			pick = ( pick - share ) / ( 1.0f - share );
	}
	[branch] if ( total <= 1e-7f || !al_visible( chosen_p, s_da_lights[ chosen ], rt_pixel_size( slice.y, view ) ) )
		return;
	al_out[ id ] = float4( air.rgb + chosen_c * ( total / chosen_w ) * air.w, air.w );
}
