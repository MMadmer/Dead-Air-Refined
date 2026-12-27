#pragma hlsl 2021
#ifndef DA_RETRO_SHEET_H
#define DA_RETRO_SHEET_H

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The vertices of a sheet that returns light (da_retro_sheet.ps), of the level's geometry (da_retro_sheet.vs) and of a
// model's (da_retro_sheet_model.vs).

struct v2p_retro_sheet
{
	float3 at : TEXCOORD0;	// the coordinates of the picture, the view depth
	float4 hpos_cur : TEXCOORD1;	// without the jitter (da_fade.h)
	float4 hpos : SV_Position;
};

#ifdef DA_RETRO_SHEET_VERTEX
// P in the space of m_W. The surface is in the depth buffer already: the sheet stands a little before it on the same ray
// of view.
v2p_retro_sheet da_retro_sheet_vertex(float4 P, float2 uv)
{
	const float3 p = mul(m_WV, P).xyz;
	v2p_retro_sheet O;
	O.at = float3(uv, p.z);
	O.hpos_cur = mul(m_WVP_nojit, P);
	O.hpos = mul(m_P, float4(p * (0.998f - 0.01f / max(p.z, 0.5f)), 1.0f));
	return O;
}
#endif

#endif // DA_RETRO_SHEET_H
