#pragma hlsl 2021
#ifndef DA_PARTICLE_LIGHT_H
#define DA_PARTICLE_LIGHT_H

#define DA_FROXEL_NO_SAMPLE
#include "da_froxel.h"
#include "da_light_grid.h"
#include "da_smoke_shadow.h"

// Lit particles (da_particle_light.cpp), after DOOM Eternal: the blended particles take the sun with its shadow (the
// froxel volume's sun visibility at the vertex and the smoke before the sun), the sky, the ambient and the local lights that reach them (the world
// light grid) at the scene's exposure, relative to the light the effects were authored for, a white surface at the
// exposure's white. Additive and multiplying particles are light themselves and stay as they are.

Texture3D s_froxel_cur;	// x: the air's density, y: the sun's visibility
// x: 1 = lit (2: QA, the light itself), y: 1 = the froxel volume is this frame's, zw: unused.
uniform float4 da_particle_light;
// The scene's light terms as combine_1 takes them: the sun light's colour (w: the clouds' share of it); the sky's
// tint (w: the weathers' blend); the ambient.
uniform float4 da_particle_sun;
static const float4 da_particle_env = da_frame.da_particle_env;
static const float4 da_particle_amb = da_frame.da_particle_amb;
TextureCube env_s0;
TextureCube env_s1;

// The light at Pw. lobe > 0 adds a forward lobe toward the eye (Vn: from the eye to Pw) for the sun and the local
// lights, at lobe times their light where the eye looks straight at them through the point: a drop of rain or a
// flake of ice is a small lens that throws the light behind it at the eye.
// The sun's visibility at Pw: the froxel volume's (the cascades and the clouds); outside the volume, or on a frame
// without it, the sun as the clouds let it through. The smoke of the effects is not in it (da_smoke_shadow.h).
float da_particle_sun_vis(float3 Pw)
{
	float vis = da_particle_sun.w;
	[branch] if (da_particle_light.y > 0.5f)
	{
		const float3 Pv = mul(m_V, float4(Pw, 1.0f)).xyz;
		[branch] if (Pv.z > da_froxel_range.x)
		{
			const float2 ndc = Pv.xy / (Pv.z * da_froxel_ray.xy);
			const float3 tc = float3(ndc.x * 0.5f + 0.5f, 0.5f - ndc.y * 0.5f, da_froxel_slice(Pv.z) / da_froxel_grid.z);
			[branch] if (all(tc == saturate(tc)))
				vis = s_froxel_cur.SampleLevel(smp_rtlinear, tc, 0).y;
		}
	}
	return vis;
}

// The sky round a point: the irradiance cube looked up and to the side, in the weather's tint.
float3 da_particle_sky()
{
	const float3 up = lerp(env_s0.SampleLevel(smp_rtlinear, float3(0.0f, 1.0f, 0.0f), 0).rgb,
		env_s1.SampleLevel(smp_rtlinear, float3(0.0f, 1.0f, 0.0f), 0).rgb, da_particle_env.w);
	const float3 side = lerp(env_s0.SampleLevel(smp_rtlinear, float3(0.7f, 0.0f, 0.7f), 0).rgb,
		env_s1.SampleLevel(smp_rtlinear, float3(0.7f, 0.0f, 0.7f), 0).rgb, da_particle_env.w);
	return da_particle_env.rgb * (0.5f * (up + side));
}

// The lamps that light Pw, with the lobe of da_particle_irradiance. They come without their shadows, so only the lamps the
// camera sees light by do: another room's stays there.
float3 da_particle_lamps(float3 Pw, float3 Vn, float lobe)
{
	float3 E = 0.0f;
	[branch] if (da_light_grid.x < 0.5f)
		return E;
	DaLightWalk walk = da_light_walk(da_grid_cell(Pw, da_light_grid_inner, da_light_grid_outer));
	uint i;
	[loop]
	while (da_light_next(walk, i))
	{
		const DaGridLight L = s_da_lights[i];
		[branch] if (!(L.info.x & DA_LIGHT_SEEN))
			continue;
		const float3 to_lamp = L.pos.xyz - Pw;
		const float k = da_grid_light_at(L, to_lamp, da_light_falloff);
		const float toward_eye = lobe > 0.0f ? pow(saturate(dot(to_lamp, Vn) * rsqrt(max(dot(to_lamp, to_lamp), 1e-4f))), 8.0f) : 0.0f;
		E += L.color.rgb * (k * (1.0f + lobe * toward_eye));
	}
	return E;
}

float3 da_particle_irradiance(float3 Pw, float3 Vn, float lobe)
{
	const float vis = da_particle_sun_vis(Pw) * da_smoke_transmittance(Pw);
	// A puff takes the sun on its lit half (the diffuse's 0.7 of lmodel.h), and the sky and the ambient from all round,
	// the sky squared like the scene's (hmodel.h).
	const float3 sky = da_particle_sky();
	const float sun_lobe = 1.0f + lobe * pow(saturate(dot(Vn, -L_sun_dir_w.xyz)), 8.0f);
	return da_particle_sun.rgb * (0.35f * vis * sun_lobe) + sky * sky + da_particle_amb.rgb + da_particle_lamps(Pw, Vn, lobe);
}

// The most light a puff or a drop takes: it is one of many quads over each other, not a surface.
#define DA_PARTICLE_LIGHT_MAX	4.0f

// The scene's exposure.
float da_particle_exposure() { return s_tonemap.Load(int3(0, 0, 0)).x; }

// The light E at the scene's exposure, 1 at the exposure's white. What is too bright keeps its hue.
float3 da_particle_exposed(float3 E)
{
	const float3 light = max(E * da_particle_exposure(), 0.0f);
	return light * min(DA_PARTICLE_LIGHT_MAX / max(max(light.r, max(light.g, light.b)), 1e-6f), 1.0f);
}

// A drop of water: lit like a puff, and a lens besides - it shows the sky round it to the eye, not the sky's light
// squared as a surface takes it. Without that a storm's rain, all sky and no sun, went near black on the dark ground
// and could not be seen at all; at night the sky is dark and so are the drops, but where a light catches them.
float3 da_particle_drop_light(float3 Pw, float3 Vn, float lobe)
{
	return da_particle_exposed(da_particle_irradiance(Pw, Vn, lobe) + da_particle_sky());
}

float3 da_particle_lighting(float3 Pw)
{
	[branch] if (da_particle_light.x < 0.5f)
		return 1.0f;
	return da_particle_exposed(da_particle_irradiance(Pw, 0.0f, 0.0f));
}

#endif
