#pragma hlsl 2021
#include "common.h"

// The dome of the sky. A mod may bring this shader or sky2.ps alone, so what lies between them is a contract: the colour with
// the second picture's weight in it and the look into either picture, as the original's sky2.ps reads them, then the
// direction in the world and the tonemap's scale. sky2.ps itself reads the colour alone.

struct vi
{
	float4	p		: POSITION;
	float4	c		: COLOR0;
	float3	tc0		: TEXCOORD0;
	float3	tc1		: TEXCOORD1;
};

struct v2p
{
	float4	c		: COLOR0;
	float3	tc0		: TEXCOORD0;
	float3	tc1		: TEXCOORD1;
	float3	dir		: TEXCOORD2;
	float	scale	: TEXCOORD3;	// the tonemap prescale the colour carries
	float4	hpos	: SV_Position;
};

v2p main (vi v)
{
	v2p		o;

	const float3	p	= v.p.xyz * float3(1000.0f, 500.0f, 1000.0f);
	o.hpos			= mul(m_WVP, float4(p, 1000.0f * v.p.w));
	o.hpos.z		= o.hpos.w;
	const float	scale	= s_tonemap.Load(int3(0, 0, 0)).x * 2.0f;
	o.c				= float4(v.c.rgb * scale, v.c.a);
	o.tc0			= v.tc0;
	o.tc1			= v.tc1;
	o.dir			= mul(m_W, float4(p, 0.0f)).xyz;
	o.scale			= scale;

	return	o;
}
