#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "common.h"
#include "da_fog_common.h"
#include "da_particle_light.h"
#include "da_rain_sheet.h"

// Snowflakes, falling and blown: a camera-facing quad over each row of the sheet, its upper corners first. The flake
// itself is drawn by da_rain_flake.ps in the quad's texture coordinates.

struct v2p_rain
{
	float2 Tex0     : TEXCOORD0;
	float4 Color    : COLOR;
	float3 wpos     : TEXCOORD1;
	float4 tctexgen : TEXCOORD2;
	float4 HPos     : SV_Position;
	float  fog      : FOG;
	float3 light    : TEXCOORD3;	// the light the flake takes (da_particle_light.h)
};

uniform float4x4 mVPTexgen;
uniform float4 da_rs_right;
uniform float4 da_rs_top;

v2p_rain main (uint vid : SV_VertexID)
{
	const rs_row S = rs_read(vid >> 2u);
	const float2 tc = float2(float(vid & 1u), float((vid >> 1u) & 1u));
	const float4 P = float4(S.P + S.own.x * (da_rs_right.xyz * (2.0f * tc.x - 1.0f) + da_rs_top.xyz * (1.0f - 2.0f * tc.y)), 1.0f);

	v2p_rain O;
	O.HPos       = mul(m_VP, P);
	O.Tex0       = tc;
	O.Color      = float4(da_rs_tint.rgb, S.alpha);
	O.wpos       = P.xyz;
	O.tctexgen   = mul(mVPTexgen, P);
	O.tctexgen.z = O.HPos.z;
	O.fog        = saturate(calc_fogging(P));
	O.light      = 1.0f;
	[branch] if (da_particle_light.x > 0.5f)
		O.light = da_particle_drop_light(P.xyz, normalize(P.xyz - eye_position), da_rain2.z >= 2.5f ? 3.0f : 0.0f);

	return O;
}
