#pragma hlsl 2021
#ifndef	SKIN_H
#define SKIN_H

#include "common.h"
//RoH & SM+
// A skeleton's vertex in the space of m_W: skinned for the frame by da_skinning.hlsl, or a rigid part's as it is.
struct 	v_model_skinned_0
{
	float4 	P	: POSITION;		// (float,float,float,1) - quantized	// short4
	float3	N	: NORMAL;		// normal				// DWORD
	float3	T	: TANGENT;		// tangent				// DWORD
	float3	B	: BINORMAL;		// binormal				// DWORD
	float2	tc	: TEXCOORD0;	// (u,v)				// short2
};

//////////////////////////////////////////////////////////////////////////////////////////

float4 	u_position	(float4 v)	{ return float4(v.xyz, 1.f);	}	// -12..+12

//////////////////////////////////////////////////////////////////////////////////////////
v_model skinning_0	(v_model_skinned_0	v)
{
	//	Swizzle for D3DCOLOUR format
	v.N			= v.N.zyx;
	v.T			= v.T.zyx;
	v.B			= v.B.zyx;

	// skinning
	v_model 	o;
	o.P 		= u_position	(v.P);
	o.N 		= unpack_normal(v.N);
	o.T 		= unpack_normal(v.T);
	o.B 		= unpack_normal(v.B);
	o.tc 		= v.tc;
	return o;
}

// The vertex without its motion: a module's shader that names it moves with its model alone. The previous position is
// POSITION1 (deffer_model_bump.vs).
float4 	skinning_prev_0	(v_model_skinned_0 v)
{
	return 	u_position	(v.P);
}

#endif
