#pragma hlsl 2021
#ifndef	rt_reflect_hlsli_included
#define	rt_reflect_hlsli_included

// What the reflection passes share (rt_reflections.hlsl, rt_gloss.hlsl, rt_gi.hlsl): the mirror ray with its
// alpha-tested candidates, the hit seen from behind, where the frame shows a point and the screen-space march along a
// ray. The includer declares `view` (RtView), `refl` (x TMax, y cone spread per metre, z screen-edge margin in pixels,
// w off-screen sun rays), `refl_mask` (x instance mask, y most looks of a march) and `rf_depth` (the depth buffer);
// with RF_MARCH `rf_range` (the depth's pyramid of nearest and farthest depths, da_hzb.cpp da_hzb_range): rf_march;
// with RF_CLOUDS `clouds` (RtClouds) and `rf_clouds` (the cloud map): the sun at a hit then passes the deck; with
// RF_LIGHTS `lights` (RtLights), the world light grid's buffers (t14, t15) and the world cache of the traced light as the
// raw output: an off-screen hit then takes the lamps' light (one shadow ray) and the light the cache holds around it.

#include "rt_material.hlsli"
#ifdef RF_LIGHTS
#include "rt_cache.hlsli"
#define DA_LIGHT_GRID_NATIVE
#include "da_light_grid.h"
#endif

// The world between the hit and the sun (the off-screen hit's shadow), and the clouds' shadow over it.
float rf_sun_visibility( float3 p, float3 n, float cone )
{
	float clouds_t = 1.0f;
#ifdef RF_CLOUDS
	clouds_t = rt_cloud_transmittance( p, view.sun.xyz, clouds, rf_clouds );
#endif
	[branch] if ( refl.w < 0.5f || dot( n, view.sun.xyz ) <= 0.0f )
		return clouds_t;
	RayDesc ray;
	ray.Origin = p + n * 0.03f;
	ray.Direction = view.sun.xyz;
	ray.TMin = 0.02f;
	ray.TMax = 1000.0f;
	RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> q;
	q.TraceRayInline( rt_scene, RAY_FLAG_NONE, RT_RAYS_SHADOW, ray );
	while ( q.Proceed() )
	{
		if ( q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE &&
			rt_alpha_solid( q.CandidateInstanceID(), q.CandidateInstanceIndex(), q.CandidateGeometryIndex(),
				q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics(), q.CandidateObjectToWorld3x4(), cone, view ) )
			q.CommitNonOpaqueTriangleHit();
	}
	return q.CommittedStatus() == COMMITTED_TRIANGLE_HIT ? 0.0f : clouds_t;
}

#ifdef RF_LIGHTS
// One shadow ray toward a lamp: 1 where it reaches it (its own fixture is not in the way).
float rf_lamp_visible( float3 p, float3 n, DaGridLight L, float cone )
{
	const float3 to_lamp = L.pos.xyz - p;
	const float dist = length( to_lamp );
	RayDesc ray;
	ray.Direction = to_lamp / max( dist, 1e-4f );
	ray.Origin = p + n * 0.03f;
	ray.TMin = 0.02f;
	ray.TMax = max( dist - 0.15f, 0.03f );
	RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> q;
	q.TraceRayInline( rt_scene, RAY_FLAG_NONE, ( L.info.x & DA_LIGHT_CARRIED ) ? RT_RAYS_SHADOW_LAMP_CARRIED : RT_RAYS_SHADOW, ray );
	while ( q.Proceed() )
	{
		if ( q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE &&
			rt_alpha_solid( q.CandidateInstanceID(), q.CandidateInstanceIndex(), q.CandidateGeometryIndex(),
				q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics(), q.CandidateObjectToWorld3x4(), cone, view ) )
			q.CommitNonOpaqueTriangleHit();
	}
	return q.CommittedStatus() == COMMITTED_TRIANGLE_HIT ? 0.0f : 1.0f;
}

// The diffuse light a lamp gives a point with no shadow, as the light volumes give it (lmodel.h plight_local).
float3 rf_lamp_light( DaGridLight L, float3 p, float3 n )
{
	const float3 to_lamp = L.pos.xyz - p;
	const float facing = dot( n, to_lamp );
	[branch] if ( facing <= 0.0f )
		return 0.0f;
	return L.color.rgb * ( da_grid_light_at( L, to_lamp, lights.falloff ) * DA_LIGHT_DIFFUSE * facing *
		rsqrt( max( dot( to_lamp, to_lamp ), 1e-6f ) ) );
}

// The lamps' light at an off-screen hit: of the lamps that reach its cell one drawn by its share of their unshadowed
// light (a reservoir of one, u in [0, 1) rescaled at each step) and its light over that share, unbiased over the frames
// the temporal passes average. Its shadow ray is saved where the lamps bring less than 3 % of `lit_luma`, the light
// already there: the estimate is then taken unshadowed.
float3 rf_hit_lamps( float3 p, float3 n, float cone, float u, float lit_luma )
{
	float total = 0.0f;
	float3 chosen_c = 0.0f;
	float chosen_w = 0.0f;
	uint chosen = 0u;
	DaLightWalk walk = da_light_walk( da_grid_cell( p, lights.inner, lights.outer ) );
	uint i;
	[loop] while ( da_light_next( walk, i ) )
	{
		const float3 c = rf_lamp_light( s_da_lights[ i ], p, n );
		const float w = dot( c, DA_LUMINANCE );
		[branch] if ( w <= 0.0f )
			continue;
		total += w;
		const float share = w / total;
		[flatten] if ( u < share )
		{
			chosen = i;
			chosen_c = c;
			chosen_w = w;
			u /= share;
		}
		else
			u = ( u - share ) / ( 1.0f - share );
	}
	[branch] if ( total <= 1e-5f )
		return 0.0f;
	const float visible = total < 0.03f * lit_luma ? 1.0f : rf_lamp_visible( p, n, s_da_lights[ chosen ], cone );
	return visible * chosen_c * ( total / max( chosen_w, 1e-6f ) );
}

// The lamps' light at an off-screen hit for a pass with no temporal accumulation (the water's mirror): the first
// `traced` lamps that light it (the grid gives the strongest first) each by its own shadow ray, the rest unshadowed - no
// frame-to-frame noise.
float3 rf_hit_lamps_each( float3 p, float3 n, float cone, uint traced )
{
	float3 sum = 0.0f;
	uint rays = 0u;
	DaLightWalk walk = da_light_walk( da_grid_cell( p, lights.inner, lights.outer ) );
	uint i;
	[loop] while ( da_light_next( walk, i ) )
	{
		const DaGridLight L = s_da_lights[ i ];
		float3 c = rf_lamp_light( L, p, n );
		[branch] if ( any( c > 0.0f ) && rays < traced )
		{
			c *= rf_lamp_visible( p, n, L, cone );
			++rays;
		}
		sum += c;
	}
	return sum;
}

// The light around an off-screen hit the world cache holds (a 0: none, or the cache is not live).
float4 rf_hit_around( float3 p, float3 n )
{
	[branch] if ( lights.cache.x == 0u )
		return 0.0f;
	return rt_cache_read( p, n, view.camera.xyz );
}
#endif

// ---- the traced ray ----------------------------------------------------------------------------

// What the shading needs of a committed hit once its query is gone.
struct RfHit
{
	float		t;				// < 0: the ray missed
	uint		instance_id;
	uint		geometry_index;
	uint		primitive;
	uint		instance_index;
	float2		bary;
	float3x4	o2w;
};

RfHit rf_trace_masked( RayDesc ray, float cone0, uint mask )
{
	RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> q;
	q.TraceRayInline( rt_scene, RAY_FLAG_NONE, mask, ray );
	while ( q.Proceed() )
	{
		if ( q.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE )
			continue;
		const float cone = cone0 + refl.y * q.CandidateTriangleRayT();
		if ( rt_alpha_solid( q.CandidateInstanceID(), q.CandidateInstanceIndex(), q.CandidateGeometryIndex(),
			q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics(), q.CandidateObjectToWorld3x4(), cone, view ) )
			q.CommitNonOpaqueTriangleHit();
	}
	RfHit h = (RfHit)0;
	h.t = -1.0f;
	[branch] if ( q.CommittedStatus() == COMMITTED_TRIANGLE_HIT )
	{
		h.t = q.CommittedRayT();
		h.instance_id = q.CommittedInstanceID();
		h.geometry_index = q.CommittedGeometryIndex();
		h.primitive = q.CommittedPrimitiveIndex();
		h.instance_index = q.CommittedInstanceIndex();
		h.bary = q.CommittedTriangleBarycentrics();
		h.o2w = q.CommittedObjectToWorld3x4();
	}
	return h;
}

RfHit rf_trace( RayDesc ray, float cone0 ) { return rf_trace_masked( ray, cone0, refl_mask.x ); }

// A hit on the back of a solid surface (the ray runs the way its vertex normal faces). Cut-out cards
// are two-sided and never count.
bool rf_from_behind( RfHit h, float3 dir )
{
	const RtGeometry g = rt_geometry_of( h.instance_id, h.geometry_index );
	[branch] if ( g.flags & RT_GEOM_ALPHA )
		return false;
	const RtTriangle tri = rt_fetch( g, h.primitive );
	const float3 w = rt_bary3( h.bary );
	const float3 n = mul( (float3x3)h.o2w, tri.v0.normal * w.x + tri.v1.normal * w.y + tri.v2.normal * w.z );
	return dot( n, dir ) > 0.0f;
}

// ---- the frame --------------------------------------------------------------------------------

// Where this frame's textures show a world point (uv; they were drawn with the jittered projection)
// and its view z.
float3 rf_frame_pos( float3 p )
{
	const float3 s = rt_project( p, view.vp );
	return float3( s.xy + view.frame.xy * view.size.zw, s.z );
}

// The view z the frame shows at uv; the sky is infinitely far.
float rf_frame_z( float2 uv )
{
	const float d = rf_depth.SampleLevel( rt_point_clamp, uv, 0 );
	return rt_is_sky( d ) ? 1e6f : rt_linear_z( d, view );
}

// 1 inside the frame, falling to 0 over the band at its border (past the border nothing is known).
float rf_edge_fade( float2 uv )
{
	const float2 px = uv * view.size.xy;
	const float2 edge = min( px - refl.z, view.size.xy - refl.z - px ) / ( 4.0f * refl.z );
	return saturate( min( edge.x, edge.y ) );
}

#ifdef RF_MARCH
#define DA_MARCH_DEPTH( p )	rf_depth.Load( int3( p, 0 ) )
#define DA_MARCH_RANGE( p )	rf_range.Load( int3( p, 0 ) )
#include "da_march.h"

// The first surface the frame shows in the way of the ray from `origin` to `t_end`: its uv (xy) and
// weight (z, 0 = none).
float3 rf_march( float3 origin, float3 dir, float t_end )
{
	[branch] if ( t_end <= 0.0f )
		return 0.0f;
	const float3 a = rf_frame_pos( origin );
	const float3 b = rf_frame_pos( origin + dir * da_march_reach( a.z, rt_dir_to_view( dir, view ).z, t_end ) );
	DaMarchFrame f;
	f.size = view.size.xy;
	f.inv_z = float2( -view.proj.x, 1.0f ) / view.proj.y;
	f.hud = view.frame.w;
	float2 at;
	[branch] if ( !da_march( float3( a.xy * f.size, a.z ), float3( b.xy * f.size, b.z ), f, refl_mask.y, at ) )
		return 0.0f;
	const float2 uv = at * view.size.zw;
	return float3( uv, rf_edge_fade( uv ) );
}
#endif

#endif	//	rt_reflect_hlsli_included
