#pragma hlsl 2021
// Ray traced reflections of glossy surfaces (raytracing.md 3.9): DOOM Eternal's coverage (raygenreflections traces every
// glossy pixel the screen space cannot answer) where the engine reflected only the sky's cube. Half resolution: one
// pixel of each 2x2 block per frame, the block's four pixels in turn (DOOM's per-frame sub-pixel offset);
// rt_gloss_temporal.hlsl rebuilds the full resolution. Runs before combine_1, which puts the result in place of the
// cube in its specular term, so everything here is linear: what the screen shows comes from the previous frame's
// HDR colour (combine_1's high target, copied at the scene grab), an off-screen hit is shaded as the water's are,
// without the tonemap. A rough surface spreads its rays by its roughness; the temporal pass averages them.
// Output premultiplied by its confidence (0 = the ray missed: the cube stays). An off-screen hit takes the frame's lamps
// and the light the world cache holds around it (raytracing.md 3.15); the first-person hands and what they hold reflect the
// world from where they are in it.

#include "rt_material.hlsli"
#include "da_material_codes.h"

cbuffer rt_gloss_constants : register( b0 )
{
	RtView	view;
	RtShade	shade;
	float4	refl;		// x TMax, y cone spread per metre, z screen-edge margin in pixels, w off-screen sun rays (0/1)
	uint4	refl_mask;	// x instance mask of the rays, y most screen-space steps of a ray, zw trace size
	float4	gloss;		// x lowest gloss traced, y gloss of the full weight, z roughness spread, w HDR of the frame copy
	RtClouds clouds;
	RtLights lights;
};

Texture2D<float>	rf_depth	: register( t0 );
Texture2D<float4>	gl_position	: register( t1 );
Texture2D<float4>	gl_normal	: register( t2 );
Texture2D<float4>	gl_albedo	: register( t3 );
Texture2D<float4>	gl_scene	: register( t4 );
TextureCube			gl_env0		: register( t5 );
TextureCube			gl_env1		: register( t6 );
TextureCube			gl_sky0		: register( t7 );
TextureCube			gl_sky1		: register( t8 );
Texture2D<float4>	rf_clouds	: register( t9 );

RWTexture2D<float4>	gl_out		: register( u0 );
RWTexture2D<float>	gl_dist		: register( u1 );

#define RF_CLOUDS
#define RF_LIGHTS
#include "rt_reflect.hlsli"

// The pixel of a 2x2 block this frame traces (rt_gloss_temporal.hlsl takes the same); every pixel when the trace is
// at full resolution.
uint2 gl_block_pixel( uint2 block )
{
	[branch] if ( refl_mask.z >= uint( view.size.x ) )
		return block;
	const uint f = view.scene.w & 3u;
	const uint2 offset = uint2( f & 1u, ( ( f >> 1 ) ^ f ) & 1u );
	return min( block * 2u + offset, uint2( view.size.xy ) - 1u );
}

// The G-buffer's material code of a pixel (gbuffer_load_data).
float gl_material( int2 pixel )
{
	const float w = gl_position.Load( int3( pixel, 0 ) ).w;
	return ( view.scene.z & RT_VIEW_GBUFFER_PACKED ) ? gbuf_unpack_mtl( w ) : abs( w );
}

// The previous frame's linear colour of a world point the current frame shows (weight 0 off its screen). A colour that is
// not a number is nothing known: a glossy surface that sees itself on the screen would otherwise keep it for good.
float4 gl_previous( float3 p )
{
	const float3 prev = rt_project( p, view.vp_prev );
	[branch] if ( prev.z <= 0.05f || any( prev.xy <= 0.0f ) || any( prev.xy >= 1.0f ) )
		return 0.0f;
	const float3 c = gl_scene.SampleLevel( rt_linear_clamp, prev.xy, 0 ).rgb * gloss.w;
	[branch] if ( !all( isfinite( c ) ) )
		return 0.0f;
	return float4( c, rf_edge_fade( prev.xy ) );
}

// The crowns' cards between the surface and what its ray found, where the rays proper pass the crowns (below Ultra): the
// light a canopy lets through, as the global illumination takes it. Without it the rays under a tree came back with the
// sunlit world beyond, a glare on every wet stone.
float gl_canopy( float3 origin, float3 dir, float tmax )
{
	[branch] if ( refl_mask.x & RT_MASK_FOLIAGE )
		return 1.0f;
	RayDesc ray;
	ray.Origin = origin;
	ray.Direction = dir;
	ray.TMin = 0.05f;
	ray.TMax = tmax;
	RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> q;
	q.TraceRayInline( rt_scene, RAY_FLAG_NONE, RT_MASK_FOLIAGE, ray );
	q.Proceed();
	return q.CommittedStatus() == COMMITTED_TRIANGLE_HIT ? 0.3f : 1.0f;
}

#define GL_FOOTPRINT 1
// The ray's alpha test by its footprint. Up to `reach` (where the footprint is a leaf wide) every candidate's texel is
// tested, as before. Past it the closest card is found as if opaque and its texel tested at the footprint's level; one
// that is open there gives way to the next card behind it, up to four times, then the card is taken: the same hit as
// the full test whenever four cards in a row are not all open, without testing the candidates behind the closest.
RfHit gl_trace( RayDesc ray, float cone0, uint mask, float reach )
{
	const float tmax = ray.TMax;
	RfHit h = (RfHit)0;
	h.t = -1.0f;
	ray.TMax = min( reach, tmax );
	[branch] if ( ray.TMax > ray.TMin )
		h = rf_trace_masked( ray, cone0, mask );
	[branch] if ( h.t >= 0.0f || reach >= tmax )
		return h;
	ray.TMin = max( reach, ray.TMin );
	ray.TMax = tmax;
	[loop] for ( uint i = 0u; i < 5u; ++i )
	{
		RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> q;
		q.TraceRayInline( rt_scene, RAY_FLAG_NONE, mask, ray );
		q.Proceed();
		[branch] if ( q.CommittedStatus() != COMMITTED_TRIANGLE_HIT )
			return h;
		const float t = q.CommittedRayT();
		[branch] if ( i == 4u || rt_alpha_solid( q.CommittedInstanceID(), q.CommittedInstanceIndex(), q.CommittedGeometryIndex(),
			q.CommittedPrimitiveIndex(), q.CommittedTriangleBarycentrics(), q.CommittedObjectToWorld3x4(), cone0 + refl.y * t, view ) )
		{
			h.t = t;
			h.instance_id = q.CommittedInstanceID();
			h.geometry_index = q.CommittedGeometryIndex();
			h.primitive = q.CommittedPrimitiveIndex();
			h.instance_index = q.CommittedInstanceIndex();
			h.bary = q.CommittedTriangleBarycentrics();
			h.o2w = q.CommittedObjectToWorld3x4();
			return h;
		}
		ray.TMin = t + max( 0.002f, 0.0005f * t );
		// (A cut hit at the ray's very end leaves no range to go on with.)
		[branch] if ( ray.TMin >= ray.TMax )
			return h;
	}
	return h;
}

[numthreads( 8, 8, 1 )]
void main( uint3 id : SV_DispatchThreadID )
{
	if ( any( id.xy >= refl_mask.zw ) )
		return;
	gl_out[ id.xy ] = 0.0f;
	gl_dist[ id.xy ] = 0.0f;
	const uint2 pixel = gl_block_pixel( id.xy );
	const float depth = rf_depth.Load( int3( pixel, 0 ) );
	[branch] if ( rt_is_sky( depth ) )
		return;
	const float z = rt_linear_z( depth, view );
	const RtSurface s = rt_surface( gl_position, gl_normal, int2( pixel ), view );
	const float g = gl_albedo.Load( int3( pixel, 0 ) ).w;
	const float mtl = gl_material( int2( pixel ) );
	// Leaves, blades and snow keep the cube: their gloss is a sheen, not a mirror.
	[branch] if ( g < gloss.x || da_is_foliage( mtl ) || da_is_snowy( mtl ) )
		return;
	// The hands are where the first-person projection puts them: their rays leave there, traced only (the screen's march
	// would find the hands themselves).
	const bool hud = rt_is_hud( depth, view );
	const float3 surface = hud ? rt_hud_world( float2( pixel ) + 0.5f, s.z, view ) :
		rt_to_world( rt_view_pos( float2( pixel ) + 0.5f, z, view ), view );
	const float3 n = normalize( rt_dir_to_world( s.n_view, view ) );
	const float3 v = normalize( surface - view.camera.xyz );
	float3 dir = reflect( v, n );
	// A rough surface spreads its mirror image; a ray that would leave below the surface grazes it instead.
	const float rough = 1.0f - g;
	const uint visit = refl_mask.z >= uint( view.size.x ) ? view.scene.w : view.scene.w >> 2;
	dir = rt_cone_dir( dir, gloss.z * rough * rough, da_sample2( pixel, visit, 0u, 1u, RT_STREAM_GLOSS ) );
	const float rise = dot( dir, n );
	[flatten] if ( rise < 0.02f )
		dir = normalize( dir + n * ( 0.02f - rise ) );

	const float z_ray = hud ? s.z : z;
	const float cone0 = rt_pixel_size( z_ray, view );
	const float3 origin = surface + n * ( ( hud ? 0.005f : 0.02f ) + 0.001f * z_ray );
	RayDesc ray;
	ray.Origin = origin;
	ray.Direction = dir;
	ray.TMin = 0.01f;
	ray.TMax = refl.x;
	// The hands sit inside the player's own shadow model: their rays pass it.
	const uint mask = hud ? ( refl_mask.x & ~RT_MASK_ACTOR ) : refl_mask.x;
#ifdef GL_FOOTPRINT
	// Where the ray's footprint (this pixel's quarter-rate share and the roughness's cone) grows a leaf (0.08 m) wide.
	const float reach = max( 0.08f - cone0, 0.0f ) / max( 2.0f * refl.y + 2.0f * gloss.z * rough * rough, 1e-6f );
	RfHit h = gl_trace( ray, cone0, mask, reach );
#else
	RfHit h = rf_trace_masked( ray, cone0, mask );
#endif
	// The raster's surface lower than the traced mesh: the ray left it through its back (rt_reflections.hlsl).
	float skipped = 0.0f;
	[branch] if ( !hud && h.t >= 0.0f && h.t < 0.5f + 0.05f * z && rf_from_behind( h, dir ) )
	{
		skipped = h.t + 0.02f;
		ray.Origin = origin + dir * skipped;
		ray.TMax = max( refl.x - skipped, 0.02f );
#ifdef GL_FOOTPRINT
		h = gl_trace( ray, cone0 + refl.y * skipped, mask, reach - skipped );
#else
		h = rf_trace_masked( ray, cone0 + refl.y * skipped, mask );
#endif
	}
	const bool traced = h.t >= 0.0f;
	const float t = traced ? skipped + h.t : refl.x;

	// What this frame shows in the ray's way short of the traced hit: grass and swaying crowns, which the scene
	// lacks or holds at rest; their colour is the previous frame's at the same point.
	const float3 seen_at = hud ? 0.0f : rf_march( origin, dir, traced ? t - max( 0.05f, 0.01f * t ) : t,
		da_sample1( pixel, visit, 0u, 1u, RT_STREAM_GLOSS ) );

	float3 color = 0.0f;
	float alpha = 0.0f;
	[branch] if ( traced && seen_at.z < 0.999f )
	{
		const float3 hit = origin + dir * t;
		float4 reused = 0.0f;
		{
			const float3 fp = rf_frame_pos( hit );
			[branch] if ( fp.z > 0.05f && all( fp.xy > 0.0f ) && all( fp.xy < 1.0f ) &&
				abs( rf_frame_z( fp.xy ) - fp.z ) < max( 0.05f, 0.01f * fp.z ) )
			{
				reused = gl_previous( hit );
				reused.w *= rf_edge_fade( fp.xy );
			}
		}
		color = reused.rgb;
		[branch] if ( reused.w < 0.999f )
		{
			const RtGeometry geo = rt_geometry_of( h.instance_id, h.geometry_index );
			const RtInstance inst = rt_instance_of( h.instance_index, view );
			const RtTriangle tri = rt_fetch( geo, h.primitive );
			const float cone = cone0 + refl.y * t;
			const RtHitSurface hs = rt_hit_surface( geo, inst, tri, h.bary, h.o2w, dir, cone, view );
			const float sun = rf_sun_visibility( hit, hs.normal, cone );
			const float3 lamps = rf_hit_lamps( hit, hs.normal, cone, da_sample1( pixel, visit, 0u, 1u, RT_STREAM_GLOSS_LAMP ), 0.0f );
			const float4 around = rf_hit_around( hit, hs.normal );
			float3 lit = rt_hit_light( hs, sun, lamps, around, shade, gl_env0, gl_env1, view );
			// as the frame copy has it (fogged from the camera), so the two blend without a seam
			lit = rt_fog_apply( lit, hit, view.camera.xyz, shade, gl_sky0, gl_sky1 );
			color = lerp( lit, reused.rgb, reused.w );
		}
		color *= gl_canopy( origin, dir, t );
		alpha = 1.0f;
	}
	[branch] if ( seen_at.z > 0.0f )
	{
		const float2 uv = seen_at.xy;
		const float zs = rf_frame_z( uv );
		const float3 ps = rt_to_world( rt_view_pos( uv * view.size.xy, zs, view ), view );
		const float4 seen = gl_previous( ps );
		const float w = seen_at.z * seen.w;
		color = lerp( color, seen.rgb, w );
		alpha = lerp( alpha, 1.0f, w );
	}
	// The weight ramps in above the lowest gloss traced, so the threshold draws no edge.
	alpha *= saturate( ( g - gloss.x ) / max( gloss.y - gloss.x, 1e-3f ) );
	gl_out[ id.xy ] = float4( color * alpha, alpha );
	gl_dist[ id.xy ] = traced ? t : 0.0f;
}
