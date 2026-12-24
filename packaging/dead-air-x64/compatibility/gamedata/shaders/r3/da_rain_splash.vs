#pragma hlsl 2021
#include "common.h"
#include "da_particle_light.h"

// Splash crowns: the mesh of dm\rain.dm as da_rain_sheet.cs stood it on the surface a drop hit, in world space. It takes no
// screen-space texgen: a soft depth fade would eat the base it stands on.

struct v_rain
{
	float4 P     : POSITION;
	float2 Tex0  : TEXCOORD0;
	float4 Color : COLOR;
};

struct v2p_splash
{
	float2 Tex0  : TEXCOORD0;
	float4 Color : COLOR;
	float3 wpos  : TEXCOORD1;
	float4 HPos  : SV_Position;
	float  fog   : FOG;
	float3 light : TEXCOORD2;	// the light the crown takes (da_particle_light.h)
};

v2p_splash main (v_rain I)
{
	v2p_splash O;
	O.HPos  = mul(m_WVP, I.P);
	O.Tex0  = I.Tex0;
	O.Color = unpack_D3DCOLOR(I.Color);
	O.wpos  = I.P.xyz;
	O.fog   = saturate(calc_fogging(I.P));
	// A splash crown is water too: it shows the sky round it (da_particle_drop_light).
	O.light = 1.0f;
	[branch] if (da_particle_light.x > 0.5f)
		O.light = da_particle_drop_light(I.P.xyz, normalize(I.P.xyz - eye_position), 0.0f);

	return O;
}
