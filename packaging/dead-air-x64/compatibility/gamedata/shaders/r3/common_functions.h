#pragma hlsl 2021
#ifndef	common_functions_h_included
#define	common_functions_h_included


#include "da_tone.h"
#include "da_velocity.h"
#include "shared\frame_constants.h"

//	contrast function
float Contrast(float Input, float ContrastPower)
{
     //piecewise contrast function
     bool IsAboveHalf = Input > 0.5 ;
     float ToRaise = saturate(2*(IsAboveHalf ? 1-Input : Input));
     float Output = 0.5*pow(ToRaise, ContrastPower);
     Output = IsAboveHalf ? 1-Output : Output;
     return Output;
}

// A lit colour as the scene keeps it: linear light at the frame's exposure (scale). The curves of the picture come at its
// end (da_display.h). The clamp also takes out what is no number, which a floating point target would keep and every
// filter after it would spread.
float3 da_scene_light(float3 rgb, float scale) { return clamp(rgb * scale, 0.0f, DA_SCENE_PEAK); }

// The same for the shaders of the archive and of mods, which is why the signature must not change: high, the light over
// def_hdr and no more than 1, went into a second target that the scene no longer has.
void tonemap( out float4 low, out float4 high, float3 rgb, float scale)
{
	low		=	da_scene_light(rgb, scale).xyzz;
	high	=	saturate(rgb*scale/def_hdr).xyzz;
}

// Foliage albedo knobs (bound in r2.cpp): .x gloss multiplier shifted by one (0 = constant
// not bound, keep stock), .z vibrance, .w debleach strength. Used by deffer_base_aref_*.
static const float4 da_foliage = da_frame.da_foliage;

// Kills BRIGHT AND COLOURLESS: a bleached branch has high luminance at near-zero saturation,
// green needles have saturation and stay untouched - unlike a flat darkening that would
// press the whole tree down at once.
float3 da_debleach( float3 c, float k )
{
	[branch] if ( k < 0.001f ) return c;
	const float  mx  = max(c.r, max(c.g, c.b));
	const float  mn  = min(c.r, min(c.g, c.b));
	const float  sat = (mx > 1e-4f) ? ((mx - mn) / mx) : 0.0f;
	const float  bl  = saturate(dot(c, DA_LUMINANCE)) * (1.0f - saturate(sat));
	return c * (1.0f - saturate(k) * bl);
}

float3 Vibrance( float3 i, half val )
{
	float luminance = dot( float3( i.rgb ), LUMINANCE_VECTOR );
	return float3( lerp( luminance, float3( i.rgb ), val ));
}

float4 sat( float4 i, half val )
{
	float luminance = dot( float3( i.rgb ), LUMINANCE_VECTOR );
	return float4( lerp( luminance, float3( i.rgb ), val ), i.w );
}

float4 combine_bloom( float3  low, float4 high)
{
        return float4( low + high.rgb, 1.h );
}

float calc_fogging( float4 w_pos )
{
	return dot(w_pos,fog_plane);
}

float2 unpack_tc_base( float2 tc, float du, float dv )
{
		return (tc.xy + float2	(du,dv))*(32.f/32768.f); //!Increase from 32bit to 64bit floating point
}

float3 calc_sun_r1( float3 norm_w )
{
	return L_sun_color*saturate(dot((norm_w),-L_sun_dir_w));
}

float3 calc_model_hemi_r1( float3 norm_w )
{
 return max(0,norm_w.y)*L_hemi_color.rgb;
}

float3 calc_model_lq_lighting( float3 norm_w )
{
	return L_material.x*calc_model_hemi_r1(norm_w) + L_ambient.rgb + L_material.y*calc_sun_r1(norm_w);
}

float3 	unpack_normal( float3 v )	{ return 2*v-1; }
float3 	unpack_bx2( float3 v )	{ return 2*v-1; }
float3 	unpack_bx4( float3 v )	{ return 4*v-2; } //!reduce the amount of stretching from 4*v-2 and increase precision
float2 	unpack_tc_lmap( float2 tc )	{ return tc*(1.f/32768.f);	} // [-1  .. +1 ]
float4	unpack_color( float4 c ) { return c.bgra; }
float4	unpack_D3DCOLOR( float4 c ) { return c.bgra; }
float3	unpack_D3DCOLOR( float3 c ) { return c.bgr; }

float3   p_hemi( float2 tc )
{
//	float3	t_lmh = tex2D (s_hemi, tc);
//	float3	t_lmh = s_hemi.Sample( smp_rtlinear, tc);
//	return	dot(t_lmh,1.h/4.h);
	float4	t_lmh = s_hemi.Sample( smp_rtlinear, tc);
	return	t_lmh.a;
}

float   get_hemi( float4 lmh)
{
	return lmh.a;
}

float   get_sun( float4 lmh)
{
	return lmh.g;
}

float3	v_hemi(float3 n)
{
	return L_hemi_color.rgb*(.5f + .5f*n.y);
}

float3	v_sun(float3 n)
{
	return L_sun_color*dot(n,-L_sun_dir_w);
}

float3	calc_reflection( float3 pos_w, float3 norm_w )
{
    return reflect(normalize(pos_w-eye_position), norm_w);
}

float4 proj_to_screen(float4 proj)
{
	float4 screen = proj;
	screen.x = (proj.x + proj.w);
	screen.y = (proj.w - proj.y);
	screen.xy *= 0.5;
	return screen;
}
float4 screen_to_proj(float2 screen, float z)
{
	float4 proj;
	proj.w = 1.0;
	proj.z = z;
	proj.x = screen.x*2 - proj.w;
	proj.y = -screen.y*2 + proj.w;
	return proj;
}
float is_in_range(float3 args)
{
	float mn = (args.x > args.y) ? 1: 0;
	float mx = (args.z > args.x) ? 1: 0;
	return mn*mx;
}

#include "gbuffer_pack.h"
#include "da_depth.h"

// The view depth of the render pixel at tc, whose stored one is z.
float gbuffer_view_z( float2 tc, float z ) { return da_view_z( int2( tc * pos_decompression_params2.xy ), z ); }

f_deffer pack_gbuffer( float4 norm, float4 pos, float4 col )
{
	f_deffer res;

	res.position	= float4( gbuf_pack_normal( norm.xyz ), pos.z, gbuf_pack_hemi_mtl( norm.w, pos.w ) );
	res.C			   = col;
	// No motion until the shader writes its own (da_velocity.h).
	res.velocity	= float2( 0, 0 );

	return res;
}

// gbuffer_load_data in its two reads, for a pass that tests where the pixel is before it needs the surface
// (da_light_volume.ps): the position's target first (P, N, the material), the albedo's (C, the gloss) after. The albedo
// target has one level, so the explicit one reads what Sample reads, in flow control too.
gbuffer_data gbuffer_load_geometry( float2 tc, float2 pos2d )
{
	gbuffer_data gbd;
	float4 P = s_position.Sample( smp_nofilter, tc );
	P.z = gbuffer_view_z( tc, P.z );
	gbd.P = float3( P.z * ( pos2d * pos_decompression_params.zw - pos_decompression_params.xy ), P.z );
	gbd.pixel = pos2d;
	gbd.N = gbuf_unpack_normal( P.xy );
	gbd.mtl = gbuf_unpack_mtl( P.w );
	gbd.hemi = gbuf_unpack_hemi( P.w );
	gbd.ground = gbuf_unpack_ground( P.w );
	gbd.set = gbuf_unpack_set( P.w );
	gbd.metal = gbuf_unpack_metal( P.w );
	gbd.C = 0;
	gbd.gloss = 0;
	return gbd;
}

void gbuffer_load_surface( inout gbuffer_data gbd, float2 tc )
{
	const float4 C = s_diffuse.SampleLevel( smp_nofilter, tc, 0 );
	gbd.C = C.xyz;
	gbd.gloss = C.w;
}

gbuffer_data gbuffer_load_data( float2 tc : TEXCOORD, float2 pos2d, int iSample )
{
	gbuffer_data gbd;

	gbd.P = float3(0,0,0);
	gbd.hemi = 0;
	gbd.mtl = 0;
	gbd.C = 0;
	gbd.N = float3(0,0,0);

	float4 P	= s_position.Sample( smp_nofilter, tc );
	P.z = gbuffer_view_z( tc, P.z );

	// 3d view space pos reconstruction math
	// center of the plane (0,0) or (0.5,0.5) at distance 1 is eyepoint(0,0,0) + lookat (assuming |lookat| ==1
	// left/right = (0,0,1) -/+ tan(fHorzFOV/2) * (1,0,0 )
	// top/bottom = (0,0,1) +/- tan(fVertFOV/2) * (0,1,0 )
	// lefttop		= ( -tan(fHorzFOV/2),  tan(fVertFOV/2), 1 )
	// righttop		= (  tan(fHorzFOV/2),  tan(fVertFOV/2), 1 )
	// leftbottom   = ( -tan(fHorzFOV/2), -tan(fVertFOV/2), 1 )
	// rightbottom	= (  tan(fHorzFOV/2), -tan(fVertFOV/2), 1 )
	gbd.P  = float3( P.z * ( pos2d * pos_decompression_params.zw - pos_decompression_params.xy ), P.z );
	gbd.pixel = pos2d;

	// reconstruct N
	gbd.N = gbuf_unpack_normal( P.xy );

	// reconstruct material
	gbd.mtl	= gbuf_unpack_mtl( P.w );

   // reconstruct hemi
   gbd.hemi = gbuf_unpack_hemi( P.w );
   gbd.ground = gbuf_unpack_ground( P.w );
   gbd.set = gbuf_unpack_set( P.w );
   gbd.metal = gbuf_unpack_metal( P.w );

   float4	C	= s_diffuse.Sample( smp_nofilter, tc );

	gbd.C		= C.xyz;
	gbd.gloss	= C.w;

	return gbd;
}

gbuffer_data gbuffer_load_data( float2 tc : TEXCOORD, float2 pos2d )
{
   return gbuffer_load_data( tc, pos2d, 0 );
}

gbuffer_data gbuffer_load_data_offset( float2 tc : TEXCOORD, float2 OffsetTC : TEXCOORD, float2 pos2d )
{
	float2  delta	  = ( ( OffsetTC - tc ) * pos_decompression_params2.xy );

	return gbuffer_load_data( OffsetTC, pos2d + delta, 0 );
}

gbuffer_data gbuffer_load_data_offset( float2 tc : TEXCOORD, float2 OffsetTC : TEXCOORD, float2 pos2d, uint iSample )
{
   float2  delta	  = ( ( OffsetTC - tc ) * pos_decompression_params2.xy );

   return gbuffer_load_data( OffsetTC, pos2d + delta, iSample );
}

float3 gbuffer_load_position(float2 tc, float2 pos2d, uint iSample)
{
	float depth = s_position.Sample(smp_nofilter, tc).z;
	depth = gbuffer_view_z(tc, depth);
	return float3(depth * (pos2d * pos_decompression_params.zw - pos_decompression_params.xy), depth);
}

float gbuffer_load_depth(float2 tc, float2 pos2d, uint iSample)
{
	return gbuffer_view_z(tc, s_position.Sample(smp_nofilter, tc).z);
}

float gbuffer_load_depth_offset(float2 tc, float2 offsetTC, float2 pos2d, uint iSample)
{
	return gbuffer_view_z(offsetTC, s_position.Sample(smp_nofilter, offsetTC).z);
}

#endif	//	common_functions_h_included
