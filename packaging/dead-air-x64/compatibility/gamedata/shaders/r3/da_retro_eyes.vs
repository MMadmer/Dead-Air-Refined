#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The eyes that return the light of a lamp (da_retro_draw.cpp): instance n is the n-th disc. An eye takes the lamps chosen for
// it from the light grid's; what it returns is the same all over the disc.

#include "common.h"
#include "da_raw_buffer.h"
#include "da_light_grid.h"
#include "da_light_units.h"
#include "da_retro.h"
#include "da_retro_eyes.h"

DA_RAW(da_retro_discs, t16);

// What an eye may be at most, against the white of the picture: a glint, not a lamp.
#define PEAK	8.0f

v2p_retro_eye main(float4 P : POSITION, uint iid : SV_InstanceID)
{
	const uint a = iid * DA_RETRO_EYE_STRIDE;
	const float4 place = asfloat(DA_LOAD4(da_retro_discs, a));
	const float4 wide = asfloat(DA_LOAD4(da_retro_discs, a + 16u));
	const float4 narrow = asfloat(DA_LOAD4(da_retro_discs, a + 32u));
	const float4 look = asfloat(DA_LOAD4(da_retro_discs, a + 48u));
	const uint4 lamps = DA_LOAD4(da_retro_discs, a + 64u);

	// The eye looks at whoever sees it: its normal is the way to the viewer.
	const float3 V = normalize(eye_position - place.xyz);
	float3 light = 0.0f;
	[loop] for (uint i = 0u; i < DA_RETRO_LAMPS && lamps[i] != 0u; ++i)
	{
		const DaGridLight lamp = s_da_lights[(lamps[i] & 0xFFFFu) - 1u];
		const float3 to_lamp = lamp.pos.xyz - place.xyz;
		const float lobe = da_retro_lobe(da_retro_half_angle(V, normalize(to_lamp), V), place.w);
		light += lamp.color.rgb * (lobe * da_grid_light_at(lamp, to_lamp, da_light_falloff) * (float(lamps[i] >> 16) / 255.0f));
	}
	light *= look.rgb * (DA_LIGHT_DIFFUSE * s_tonemap.Load(int3(0, 0, 0)).x);
	light *= min(1.0f, PEAK / max(max(light.r, light.g), max(light.b, 1e-6f)));

	v2p_retro_eye O;
	// Room for the soft edge.
	O.disc = P.xy * (1.0f + 0.5f / wide.w);
	O.light = float4(light, wide.w);
	O.hpos = mul(m_VP, float4(place.xyz + wide.xyz * O.disc.x + narrow.xyz * O.disc.y, 1.0f));
	return O;
}
