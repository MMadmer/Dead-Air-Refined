#pragma hlsl 2021
#ifndef da_sss_h_included
#define da_sss_h_included

// Screen-space contact shadows (ported from the sibling engine, d13e266).
//
// The sun shadow map covers tens of metres at one resolution, so anything thinner than a
// texel - a grass blade at its root - never reaches it and appears to float above the
// ground. This ray marches through the depth buffer toward the sun and catches exactly that
// scale. Near sun pass only: in the far cascade at 160 m the whole ray is shorter than one
// pixel.
//
// Known limits of the technique, not bugs:
//   - only VISIBLE geometry casts; an object behind the camera gives no shadow;
//   - at the screen edge the ray leaves the frame and the shadow cuts off, hence the
//     short ray length;
//   - the depth buffer is flat and knows no object thickness. da_sss.z is that assumed
//     thickness: a depth gap larger than it counts as "the ray passed BEHIND the object".

// x = strength (0 = off), y = ray length in metres, z = thickness, w = step count.
uniform float4 da_sss;

// Screen point from a view-space position, using the same pair of numbers
// gbuffer_load_data uses to reconstruct the position. No projection matrix needed:
//   P.xy = P.z * ( px * dp.zw - dp.xy )   =>   px = ( P.xy / P.z + dp.xy ) / dp.zw
// dp.zw is per render PIXEL (px), so the uv is px over the render size. Returned as px, the march stopped at its
// first step on every pixel past (1, 1): the contact shadows never cast.
float2 da_sss_project( float3 pv )
{
	return ( pv.xy / max( pv.z, 0.001f ) + pos_decompression_params.xy ) / pos_decompression_params.zw *
		pos_decompression_params2.zw;
}

// The ray's step on the screen (pixels): the width of the thinnest caster, a blade of grass at its pixel floor. A longer
// one steps over it on some pixels and not on others, and the shadow falls apart into stripes, or into dots when the
// start is jittered.
#define DA_SSS_STEP_PX	2.0f

// The march from pv along dir (unit, view space, toward the light) over len metres at most. Returns a lighting factor:
// 1 = lit, 0 = fully shadowed.
float da_contact_shadow( float3 pv, float3 dir, float len )
{
	// The steps the ray crosses on the screen, at most da_sss.w: up close it ends sooner, where the shadow map's texels
	// are fine enough to go on from.
	const float2 span = ( da_sss_project( pv + dir * len ) - da_sss_project( pv ) ) * pos_decompression_params2.xy;
	const float  need = max( length( span ) / DA_SSS_STEP_PX, 3.0f );
	const int    steps = (int)min( need, max( da_sss.w, 3.0f ) );
	const float  thick = da_sss.z;
	const float  dstep = len / need;
	// How far behind a surface the ray counts as behind it: two steps, so that the surface the ray leaves never shadows
	// itself, at most two centimetres.
	const float  bias = min( 0.02f, 2.0f * dstep );

	const float start = 0.5f;
	float3 rp = pv + dir * dstep * start;

	float occ = 0.0f;

	[loop]
	for ( int i = 0; i < steps; i++ )
	{
		rp += dir * dstep;

		const float2 uv = da_sss_project( rp );
		[branch] if ( uv.x < 0.0f || uv.x > 1.0f || uv.y < 0.0f || uv.y > 1.0f )
			break;

		// Scene depth at that screen point - the raw value the position buffer carries in .z.
		// With MSAA the position target is a Texture2DMS, which has no SampleLevel at all: the
		// march has to Load sample zero instead. Without this the whole sun accumulator fails to
		// COMPILE the moment a player turns MSAA on with contact shadows enabled, which lands as
		// a hard fault in the middle of a level load.
#ifdef USE_MSAA
		const float scene_z = s_position.Load( int3( uv * pos_decompression_params2.xy, 0 ), 0 ).z;
#else
		const float scene_z = gbuffer_view_z( uv, s_position.SampleLevel( smp_nofilter, uv, 0 ).z );
#endif

		// The sky casts no shadow.
		[branch] if ( scene_z < 0.05f )
			continue;

		const float diff = rp.z - scene_z;

		// Hit: the ray ended up behind a surface, but not deeper than its assumed thickness.
		// The upper bound is mandatory - without it any object would be infinitely deep and
		// drag its shadow across the whole scene.
		// Two ramps instead of a step: behind by the bias starts to count, one step deeper
		// counts fully, and the thickness bound fades over its upper half.
		const float hit = saturate( ( diff - bias ) / dstep ) * saturate( ( thick - diff ) / ( 0.5f * thick ) );

		// Fade toward the ray end, otherwise the length limit shows as a hard step.
		const float fade = saturate( 1.0f - ( start + (float)i ) / (float)steps );
		occ = max( occ, hit * fade );

		[branch] if ( hit >= 1.0f )
			break;
	}

	return saturate( 1.0f - occ * da_sss.x );
}

// The sun's: light_dir_view points AT the surface, so the ray walks against it.
float da_screen_space_shadow( float3 pv, float3 light_dir_view )
{
	[branch] if ( da_sss.x <= 0.001f )
		return 1.0f;
	return da_contact_shadow( pv, -normalize( light_dir_view ), da_sss.y );
}

// A local light's (DOOM Eternal shades its characters with per-light contact shadows): the ray toward the light
// at view position light_pos, at most half way to it, within 25 m of the eye (fading out over the last 5).
float da_local_contact_shadow( float3 pv, float3 light_pos )
{
	[branch] if ( da_sss.x <= 0.001f || pv.z > 25.0f )
		return 1.0f;
	const float3 to_light = light_pos - pv;
	const float dist = length( to_light );
	const float s = da_contact_shadow( pv, to_light / max( dist, 1e-3f ), min( da_sss.y, 0.5f * dist ) );
	return lerp( s, 1.0f, saturate( ( pv.z - 20.0f ) * 0.2f ) );
}

#endif
