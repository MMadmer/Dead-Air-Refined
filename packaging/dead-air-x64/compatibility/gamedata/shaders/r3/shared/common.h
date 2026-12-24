#pragma hlsl 2021
//////////////////////////////////////////////////
//  All comments by Nivenhbro are preceded by !
/////////////////////////////////////////////////


#ifndef SHARED_COMMON_H
#define SHARED_COMMON_H

#include "frame_constants.h"

//	Used by VS
cbuffer	dynamic_transforms
{
	uniform float4x4		m_WVP;		//	World View Projection composition
	uniform float3x4		m_WV;
	uniform float3x4	    m_W;
	//	Used by VS only
	uniform float4		L_material;	// 0,0,0,mid
	uniform float4          hemi_cube_pos_faces;
	uniform float4          hemi_cube_neg_faces;
	uniform	float4 		dt_params;	//	Detail params
}

cbuffer	shader_params
{
	float	m_AlphaRef;
}

static const float3x4	m_V				= da_view.m_V;
static const float4x4	m_P				= da_view.m_P;
static const float4x4	m_VP			= da_view.m_VP;

static const float4		timers			= da_frame.timers;

static const float4		fog_plane		= da_view.fog_plane;
static const float4		fog_params		= da_frame.fog_params;		// x=near*(1/(far-near)), ?,?, w = -1/(far-near)
static const float4		fog_color		= da_frame.fog_color;

static const float4		L_ambient		= da_frame.L_ambient;		// L_ambient.w = skynbox-lerp-factor
static const float3		L_sun_color		= da_frame.L_sun_color;
static const float3		L_sun_dir_w		= da_frame.L_sun_dir_w;
static const float4		L_hemi_color	= da_frame.L_hemi_color;
static const float3		L_sun_dir_e		= da_view.L_sun_dir_e;

static const float3		eye_position	= da_frame.eye_position;
static const float3		eye_direction	= da_frame.eye_direction;

static const float4		pos_decompression_params	= da_frame.pos_decompression_params;
static const float4		pos_decompression_params2	= da_frame.pos_decompression_params2;

/*
//




uniform float4x4 	m_texgen;
//uniform float4x4 	mVPTexgen;
uniform float3		eye_normal;
*/

float 	calc_cyclic 	(float x)				
{
	float 	phase 	= 1/(2*3.141592653589f);
	float 	sqrt2	= 1.4142136f;
	float 	sqrt2m2	= 2.8284271f;
	float 	f 	= sqrt2m2*frac(x)-sqrt2;	// [-sqrt2 .. +sqrt2] !No changes made, but this controls the grass wave (which is violent if I must say)
	return 	(f*f - 1.f);				// [-1     .. +1]
}

float2 	calc_xz_wave 	(float2 dir2D, float frac)		
{
	// Beizer
	float2  ctrl_A	= float2(0.f,		0.f	);
	float2 	ctrl_B	= float2(dir2D.x,	dir2D.y	);
	return  lerp	(ctrl_A, ctrl_B, frac);			//!This calculates tree wave. No changes made
}


#endif
