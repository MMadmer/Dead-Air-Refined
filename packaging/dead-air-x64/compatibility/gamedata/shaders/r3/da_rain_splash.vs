#pragma hlsl 2021
#include "common.h"
#include "da_particle_light.h"
#include "da_rain_sheet.h"

// Splash crowns: the mesh of dm\rain.dm once a row of the sheet, stood on the surface the drop hit and turned about its
// normal. It takes no screen-space texgen: a soft depth fade would eat the base it stands on.

ByteAddressBuffer da_rs_mesh : register(t1);	// 20 bytes a vertex: place, texture coordinates

struct v2p_splash
{
	float2 Tex0  : TEXCOORD0;
	float4 Color : COLOR;
	float3 wpos  : TEXCOORD1;
	float4 HPos  : SV_Position;
	float  fog   : FOG;
	float3 light : TEXCOORD2;	// the light the crown takes (da_particle_light.h)
};

v2p_splash main (uint vid : SV_VertexID, uint crown : SV_InstanceID)
{
	const rs_row S = rs_read(crown);
	const float3 V = asfloat(da_rs_mesh.Load3(vid * 20u)) * S.own.w;
	const float3 up = float3(S.own.x, sqrt(saturate(1.0f - dot(S.own.xy, S.own.xy))), S.own.y);
	const float3 a = normalize(cross(up, abs(up.x) < 0.7f ? float3(1.0f, 0.0f, 0.0f) : float3(0.0f, 0.0f, 1.0f)));
	const float3 b = cross(up, a);
	float sn, cs;
	sincos(S.own.z, sn, cs);
	const float3 x = a * cs + b * sn;
	const float4 P = float4(S.P + x * V.x + up * V.y + cross(x, up) * V.z, 1.0f);

	v2p_splash O;
	O.HPos  = mul(m_VP, P);
	O.Tex0  = asfloat(da_rs_mesh.Load2(vid * 20u + 12u));
	O.Color = float4(da_rs_tint.rgb, S.alpha);
	O.wpos  = P.xyz;
	O.fog   = saturate(calc_fogging(P));
	// A splash crown is water too: it shows the sky round it (da_particle_drop_light).
	O.light = 1.0f;
	[branch] if (da_particle_light.x > 0.5f)
		O.light = da_particle_drop_light(P.xyz, normalize(P.xyz - eye_position), 0.0f);

	return O;
}
