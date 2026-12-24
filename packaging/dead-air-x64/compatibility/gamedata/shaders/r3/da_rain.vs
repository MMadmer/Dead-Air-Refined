#pragma hlsl 2021
#include "common.h"
#include "da_fog_common.h"
#include "da_particle_light.h"
#include "da_rain_sheet.h"

// The rain's streaks: a camera-facing quad over each row of the sheet, in world space, the trailing pair of its corners
// first. The rest it hands on is what the pixel shader needs to fog the streak, light it and soften it against the scene.

struct v2p_rain
{
	float2 Tex0     : TEXCOORD0;
	float4 Color    : COLOR;
	float3 wpos     : TEXCOORD1;
	float4 tctexgen : TEXCOORD2;
	float4 HPos     : SV_Position;
	float  fog      : FOG;
	float3 light    : TEXCOORD3;	// the light the drop takes (da_particle_light.h)
};

uniform float4x4 mVPTexgen;

v2p_rain main (uint vid : SV_VertexID)
{
	const rs_row S = rs_read(vid >> 2u);
	const float3 D = S.own.xyz;
	const float len = abs(S.own.w);
	const bool tail = (vid & 2u) == 0u;
	const bool right = (vid & 1u) != 0u;

	// The side is left at the sine of the angle between the view and the streak, so one seen along its axis thins to a
	// sliver by itself.
	const float3 way = normalize(S.P - D * (0.5f * len) - eye_position);
	const float3 side = cross(way, D) * (right ? da_rs_draw.y : -da_rs_draw.y);
	const float4 P = float4((tail ? S.P - D * len : S.P) + side, 1.0f);
	const float2 tc = float2(tail ? 0.0f : 1.0f, right ? 0.0f : 1.0f);

	v2p_rain O;
	O.HPos       = mul(m_VP, P);
	O.Tex0       = S.own.w > 0.0f ? tc : 1.0f - tc;
	// The tail fades like motion blur, the head stays solid.
	O.Color      = float4(da_rs_tint.rgb, S.alpha * (tail ? 0.35f : 1.0f));
	O.wpos       = P.xyz;
	O.tctexgen   = mul(mVPTexgen, P);
	O.tctexgen.z = O.HPos.z;
	O.fog        = saturate(calc_fogging(P));
	// Lit like the particles; a drop is a lens, with a forward lobe on the High rung of the rain's ladder.
	O.light      = 1.0f;
	[branch] if (da_particle_light.x > 0.5f)
		O.light = da_particle_drop_light(P.xyz, normalize(P.xyz - eye_position), da_rain2.z >= 2.5f ? 3.0f : 0.0f);

	return O;
}
