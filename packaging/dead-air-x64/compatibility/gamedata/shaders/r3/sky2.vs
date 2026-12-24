#pragma hlsl 2021
#include "common.h"

// The dome of the sky, with the direction in the world its pictures are read by (sky2.ps).

struct vi
{
	float4	p		: POSITION;
	float4	c		: COLOR0;
	float3	tc0		: TEXCOORD0;
	float3	tc1		: TEXCOORD1;
};

struct v2p
{
	float3	c		: COLOR0;
	float3	dir		: TEXCOORD0;
	float	scale	: TEXCOORD1;	// the tonemap prescale the colour carries
	float4	hpos	: SV_Position;
};

v2p main (vi v)
{
	v2p		o;

	const float3	p	= v.p.xyz * float3(1000.0f, 500.0f, 1000.0f);
	o.hpos			= mul(m_WVP, float4(p, 1000.0f * v.p.w));
	o.hpos.z		= o.hpos.w;
	const float	scale	= s_tonemap.Load(int3(0, 0, 0)).x * 2.0f;
	o.c				= v.c.rgb * scale;
	o.dir			= mul(m_W, float4(p, 0.0f)).xyz;
	o.scale			= scale;

	return	o;
}
