#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#ifndef DA_RAIN_SHEET_H
#define DA_RAIN_SHEET_H

// What da_rain_sheet.cs left of the rain sheet, as its three draws read it (da_rain.vs, da_rain_flake.vs,
// da_rain_splash.vs): 32 bytes a row, the place and the alpha first.
ByteAddressBuffer	da_rs_rows	: register(t0);
uniform float4		da_rs_draw;	// x the section's first row, y half the width of a streak per unit of its sine
uniform float4		da_rs_tint;	// rgb the colour of what falls

struct rs_row
{
	float3	P;
	float	alpha;
	float4	own;
};

rs_row	rs_read	(uint i)
{
	const uint at = (uint(da_rs_draw.x) + i) * 32u;
	const float4 a = asfloat(da_rs_rows.Load4(at));
	rs_row r;
	r.P = a.xyz;
	r.alpha = a.w;
	r.own = asfloat(da_rs_rows.Load4(at + 16u));
	return r;
}

#endif // DA_RAIN_SHEET_H
