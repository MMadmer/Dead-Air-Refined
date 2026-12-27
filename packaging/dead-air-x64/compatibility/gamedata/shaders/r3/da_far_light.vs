#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "common.h"

struct vv
{
	float4 P	: POSITION;
	float4 c	: COLOR0;
	float2 tc	: TEXCOORD0;
};

struct v2p
{
	float3 c	: COLOR0;
	float2 tc	: TEXCOORD0;
	float4 hpos	: SV_Position;
};

v2p main (vv v)
{
	v2p o;
	o.hpos	= mul(m_WVP, v.P);
	o.c		= unpack_D3DCOLOR(v.c).rgb;
	o.tc	= v.tc;
	return o;
}
