#pragma hlsl 2021
#include "common.h"
#define DA_FROXEL_NO_SAMPLE
#include "da_froxel.h"
#include "da_torch_beam.h"
#include "da_smoke_shadow.h"

// Front to back along every column of the froxel grid (da_froxel.h): what the air has scattered toward the eye up to
// the far edge of each slice and how much of what lies behind it still gets through. Each slice's in-scatter is
// integrated against its own extinction (Hillaire 2015): the air scatters what it takes out of the light, so a slice
// adds the lit share of 1 - its transmittance and no more. The light is the sun's where the cascades and the clouds
// let it through, and the player's torch inside its cone. The other lamps' light, their shadows in it already
// (da_froxel_lamps.cs, rt/rt_air_lamps.hlsl), is what each metre of the air scatters toward the eye: the denser air's more,
// dimmed by the fog as what stands there is. The smoke of the effects dims all of it that is behind the smoke, and the sun's
// that is in its shadow; what the smoke itself scatters its own march brings (da_effect_volume_march.cs), and the march
// does not know this light, so nothing is taken twice.

Texture3D s_froxel_cur;
Texture3D s_froxel_lamps;
Texture3D<float> s_smoke_air;	// how dense the smoke is, a metre (da_effect_volume_air.cs)
RWTexture3D<float4> u_froxel_int : register(u0);

// rgb: the colour of the light the air scatters, times the weather's strength (isotropic: the shafts must not crowd
// the sun); w: unused.
uniform float4 da_froxel_sun;
// The player's torch in view space (r4_rendertarget_phase_froxels.cpp): xyz its position, w 1 / range^2 (0: none);
// xyz its direction, w the cosine of its half cone; rgb its light at the beam's strength, w the cosine where the
// cone's edge has faded in, or 2 and 3 for the narrow and the wide beam of da_torch_beam.h. From the eye it needs no shadow: what hides the beam lies behind the hider on screen too.
uniform float4 da_froxel_torch_pos;
uniform float4 da_froxel_torch_dir;
uniform float4 da_froxel_torch_col;
// x: 1 while lamps light the air this frame, y: 1 over the air's mean density, zw: unused.
uniform float4 da_froxel_air_lamps;
uniform float4 da_smoke_air;	// x: 1 while there is smoke in the air of this frame, yzw: unused.
uniform float4x4 m_froxel_v2w;	// view -> world

// The torch's light at view point P: the lamps' quadratic fall-off, the cone's soft edge.
float3 da_froxel_torch(float3 P)
{
	const float3 d = P - da_froxel_torch_pos.xyz;
	const float r2 = dot(d, d);
	float att = saturate(1.0f - r2 * da_froxel_torch_pos.w);
	att *= att;
	const float axial = dot(d, da_froxel_torch_dir.xyz);
	[branch] if (da_froxel_torch_col.w > 1.5f)
		att *= axial > 0.0f ? da_torch_beam(da_froxel_torch_col.w > 2.5f, r2, axial, da_froxel_torch_dir.w) : 0.0f;
	else
	{
		// The beam fades in from the cone's edge most of the way to its axis, squared: a torch's hot centre, no rim.
		const float edge = smoothstep(da_froxel_torch_dir.w, da_froxel_torch_col.w, axial * rsqrt(max(r2, 1e-4f)));
		att *= edge * edge;
	}
	return da_froxel_torch_col.rgb * att;
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
	[branch] if (any(id.xy >= uint2(da_froxel_grid.xy)))
		return;
	const float2 uv = (float2(id.xy) + 0.5f) / da_froxel_grid.xy;
	const bool torch = da_froxel_torch_pos.w > 0.0f;
	const bool shaded = da_smoke_casts() && any(da_froxel_sun.rgb > 0.0f);
	// The column in the space of the smoke's shadow: the eye and what a metre of view depth adds.
	const float3 eye = mul(m_da_smoke, float4(mul(m_froxel_v2w, float4(0.0f, 0.0f, 0.0f, 1.0f)).xyz, 1.0f));
	const float3 metre = mul(m_da_smoke, float4(mul(m_froxel_v2w, float4(da_froxel_view(uv, 1.0f), 0.0f)).xyz, 0.0f));
	float3 light = 0.0f;
	float T = 1.0f, clear = 1.0f;	// through the air, through the smoke
	const uint slices = uint(da_froxel_grid.z);
	[loop]
	for (uint i = 0; i < slices; ++i)
	{
		const float2 v = s_froxel_cur.Load(int4(id.xy, i, 0)).xy;
		const float dz = da_froxel_depth(float(i + 1)) - da_froxel_depth(float(i));
		const float Ts = exp(-v.x * dz);
		float3 lit = da_froxel_sun.rgb * v.y;
		[branch] if (shaded && v.y > 0.0f)
			lit *= da_smoke_through(da_smoke_before(eye + metre * da_froxel_depth(float(i) + 0.5f)));
		[branch] if (torch)
			lit += da_froxel_torch(da_froxel_view(uv, da_froxel_depth(float(i) + 0.5f)));
		// Half of a slice's smoke is before the light of the slice.
		float half_slice = 1.0f;
		[branch] if (da_smoke_air.x > 0.0f)
			half_slice = exp(-0.5f * dz * s_smoke_air.SampleLevel(smp_rtlinear, float3(uv, (float(i) + 0.5f) / da_froxel_grid.z), 0));
		clear *= half_slice;
		light += clear * T * lit * (1.0f - Ts);
		[branch] if (da_froxel_air_lamps.x > 0.0f)
		{
			const float s = float(i) + 0.5f;
			const float fog = saturate(length(da_froxel_view(uv, da_froxel_depth(s))) * fog_params.w + fog_params.x);
			light += s_froxel_lamps.SampleLevel(smp_rtlinear, float3(uv, s / da_froxel_grid.z), 0).rgb *
				(clear * v.x * da_froxel_air_lamps.y * dz * (1.0f - fog));
		}
		T *= Ts;
		clear *= half_slice;
		u_froxel_int[uint3(id.xy, i)] = float4(light, T);
	}
}
