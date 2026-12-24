#pragma hlsl 2021
#include "common.h"
#include "da_flash.h"

// The dome of the sky. What it hands on is what every dome's pixel shader is made to read, a mod's own among them: the
// colour with the second picture's share, and the looks into the two pictures. The flash's share of the colour is not in
// it: the pixel shader puts a glow about the discharge. The direction in the world and the prescale, from TEXCOORD2 on,
// are for a shader of a mod's that does; the game's own (sky2.ps) reads the colour alone and finds the rest by the pixel.

struct vi
{
	float4	p		: POSITION;
	float4	c		: COLOR0;
	float3	tc0		: TEXCOORD0;
	float3	tc1		: TEXCOORD1;
};

struct v2p
{
	float4	c		: COLOR0;		// rgb the tonemap-prescaled sky colour, w the second picture's share
	float3	tc0		: TEXCOORD0;	// the looks into the pictures, as they were painted
	float3	tc1		: TEXCOORD1;
	float3	dir		: TEXCOORD2;	// in the world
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
	o.c				= float4(max(v.c.rgb - da_flash_sky.rgb, 0.0f) * scale, v.c.a);
	o.tc0			= v.tc0;
	o.tc1			= v.tc1;
	o.dir			= mul(m_W, float4(p, 0.0f)).xyz;
	o.scale			= scale;

	return	o;
}
