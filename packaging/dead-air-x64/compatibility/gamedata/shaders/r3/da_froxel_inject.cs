#pragma hlsl 2021
#include "common.h"
#define DA_FROXEL_NO_SAMPLE
#include "da_froxel.h"
#include "da_clouds.h"
#include "da_wind_air.h"

// The air of every froxel (da_froxel.h): its density per metre and the sun it sees through the cascades and the
// clouds, at DOOM Eternal's depth jitter inside the slice, with the previous frame's values reprojected into it. The
// integration turns them into the sunlit air's glow; the lit particles read the sun's share.

Texture2DArray s_smap_array;	// the sun cascades, slice = cascade
SamplerComparisonState smp_smap;
Texture2D s_cloud_map;
Texture2D s_blue_noise;
Texture3D s_froxel_hist;
RWTexture3D<float2> u_froxel : register(u0);

uniform float4x4 m_froxel_v2w;		// view -> world
uniform float4x4 m_froxel_reproj;	// view -> the previous frame's clip space (unjittered)
uniform float4x4 m_froxel_shadow0;	// view -> cascade texture space, near
uniform float4x4 m_froxel_shadow1;	// middle
uniform float4x4 m_froxel_shadow2;	// far
// x: scattering per metre at the height w (world y), y: its fall-off with height per metre, z: the noise's share.
uniform float4 da_froxel_media;
// xyz: the medium's drift with the wind (m, wrapped at the noise's period), w: the noise's frequency (1 / m).
uniform float4 da_froxel_wind;
// x: this frame's depth jitter phase 0..1, y: the cascades to read, z: the history's share kept (0: no history),
// w: where a walk of the stirred air stands, 0..1.
uniform float4 da_froxel_frame;
// x: the seconds of a walk, y: 1 / the speed of the air at which the wisps are all broken up (s/m).
uniform float4 da_froxel_stir;

// Value noise over a lattice periodic in 256 cells (the wind's drift wraps at that period), 0..1.
float da_froxel_noise(float3 p)
{
	const float3 i = floor(p);
	float3 f = p - i;
	f = f * f * (3.0f - 2.0f * f);
	const float3 a = i - 256.0f * floor(i * (1.0f / 256.0f));
	const float3 b = (a + 1.0f) - 256.0f * floor((a + 1.0f) * (1.0f / 256.0f));
	const float c000 = da_lattice_hash3(a.x, a.y, a.z, 11u), c100 = da_lattice_hash3(b.x, a.y, a.z, 11u);
	const float c010 = da_lattice_hash3(a.x, b.y, a.z, 11u), c110 = da_lattice_hash3(b.x, b.y, a.z, 11u);
	const float c001 = da_lattice_hash3(a.x, a.y, b.z, 11u), c101 = da_lattice_hash3(b.x, a.y, b.z, 11u);
	const float c011 = da_lattice_hash3(a.x, b.y, b.z, 11u), c111 = da_lattice_hash3(b.x, b.y, b.z, 11u);
	return lerp(lerp(lerp(c000, c100, f.x), lerp(c010, c110, f.x), f.y),
		lerp(lerp(c001, c101, f.x), lerp(c011, c111, f.x), f.y), f.z);
}

// The wisps at a place of the medium; broken up (0..1), a fifth as large.
float da_froxel_wisps(float3 q, float broken)
{
	float whole = 0.0f, eddies = 0.0f;
	const float half_size = da_froxel_noise(q * 2.0f + 31.0f);
	[branch] if (broken < 1.0f)
		whole = da_froxel_noise(q) * 0.65f + half_size * 0.35f;
	[branch] if (broken > 0.0f)
		eddies = da_froxel_noise(q * 5.0f + 57.0f) * 0.65f + half_size * 0.35f;
	return lerp(whole, eddies, broken);
}

// The wisps where a local source moves the air: what is here now was carried here along the way back. The way grows for
// the seconds of a walk and starts over; two walks half a turn apart, each unseen as it starts, make the air flow on.
// (That is seen as a flow only where a walk is longer than a wisp: hence the small ones in fast air.)
float da_froxel_stirred(float3 Pw, float3 air)
{
	const float broken = saturate(length(air) * da_froxel_stir.y);
	float n[2];
	float3 q[2];
	[unroll] for (uint i = 0u; i < 2u; ++i)
	{
		const float age = da_froxel_stir.x * frac(da_froxel_frame.w + 0.5f * float(i));
		q[i] = (da_wind_air_walk(Pw, -age, 4u) + da_froxel_wind.xyz) * da_froxel_wind.w;
		n[i] = da_froxel_wisps(q[i], broken);
	}
	const float second = abs(1.0f - 2.0f * da_froxel_frame.w);
	// (The mean of two places far apart is flatter than either: its contrast is given back.)
	const float contrast = lerp(1.0f, rsqrt(second * second + (1.0f - second) * (1.0f - second)), saturate(distance(q[0], q[1]) * (1.0f + 4.0f * broken)));
	return 0.5f + (lerp(n[0], n[1], second) - 0.5f) * contrast;
}

// Thinner with height; wisps drifting with the wind, the mean density kept.
float da_froxel_density(float3 Pw)
{
	float d = da_froxel_media.x * exp(-clamp(Pw.y - da_froxel_media.w, -40.0f, 400.0f) * da_froxel_media.y);
	[branch] if (da_froxel_media.z > 0.0f)
	{
		const float3 air = da_wind_air_at(Pw);
		float n;
		[branch] if (dot(air, air) > 0.01f)
			n = da_froxel_stirred(Pw, air);
		else
			n = da_froxel_wisps((Pw + da_froxel_wind.xyz) * da_froxel_wind.w, 0.0f);
		d *= lerp(1.0f, smoothstep(0.2f, 0.8f, n) * 2.0f, da_froxel_media.z);
	}
	return d;
}

float da_froxel_cascade(float4x4 m, float3 Pv, float slice, inout bool found)
{
	const float4 s = mul(m, float4(Pv, 1.0f));
	const float3 t = s.xyz / s.w;
	[branch] if (all(abs(t.xy - 0.5f) < 0.495f) && t.z > 0.0f && t.z < 1.0f)
	{
		found = true;
		return s_smap_array.SampleCmpLevelZero(smp_smap, float3(t.xy, slice), t.z).x;
	}
	return 1.0f;
}

// The sun through the finest cascade that holds the point; beyond them all the air is lit.
float da_froxel_sun_vis(float3 Pv)
{
	bool found = false;
	float v = 1.0f;
	[branch] if (da_froxel_frame.y > 0.5f)
		v = da_froxel_cascade(m_froxel_shadow0, Pv, 0.0f, found);
	[branch] if (!found && da_froxel_frame.y > 1.5f)
		v = da_froxel_cascade(m_froxel_shadow1, Pv, 1.0f, found);
	[branch] if (!found && da_froxel_frame.y > 2.5f)
		v = da_froxel_cascade(m_froxel_shadow2, Pv, 2.0f, found);
	return v;
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
	[branch] if (any(id >= uint3(da_froxel_grid.xyz)))
		return;

	// Jittered in depth only, inside the slice: the frame's phase and a blue-noise offset per column.
	const float2 bn = s_blue_noise.Load(int3(id.xy & 127u, 0)).xy;
	const float jitter = frac(da_froxel_frame.x + bn.x);
	const float2 uv = (float2(id.xy) + 0.5f) / da_froxel_grid.xy;
	const float3 Pv = da_froxel_view(uv, da_froxel_depth(float(id.z) + jitter));
	const float3 Pw = mul(m_froxel_v2w, float4(Pv, 1.0f)).xyz;

	float2 cur = float2(da_froxel_density(Pw), da_froxel_sun_vis(Pv) * da_cloud_transmittance(s_cloud_map, Pw));

	// The froxel's centre in the previous frame: its share of the history while it was on screen and in the grid.
	[branch] if (da_froxel_frame.z > 0.0f)
	{
		const float4 prev = mul(m_froxel_reproj, float4(da_froxel_view(uv, da_froxel_depth(float(id.z) + 0.5f)), 1.0f));
		[branch] if (prev.w > da_froxel_range.x)
		{
			const float3 tc = float3(prev.xy / prev.w * float2(0.5f, -0.5f) + 0.5f, da_froxel_slice(prev.w) / da_froxel_grid.z);
			[branch] if (all(tc == saturate(tc)))
				cur = lerp(cur, s_froxel_hist.SampleLevel(smp_rtlinear, tc, 0).xy, da_froxel_frame.z);
		}
	}
	u_froxel[id] = cur;
}
