#pragma hlsl 2021
#include "da_sky_air.h"
#include "da_sky_model.h"

// The clear sky of da_sky_model.h: every look and every height of the sun walked through the air once, by the first
// scattering and the ones after it (da_sky_multiple.cs). da_sky_shares.cs makes shares of the mean light of it.

Texture2D s_sky_multiple;
sampler smp_rtlinear;
RWTexture3D<float4> u_sky_light : register(u0);

static const uint STEPS = 40;
// The light of the night, a hundred-thousandth of the sun's: the glow of a set sun fades into it, whatever its colour.
static const float3 NIGHT = 2e-6f;

[numthreads(4, 4, 4)]
void main(uint3 id : SV_DispatchThreadID)
{
	const float3 at = float3(id) / (DA_SKY_MODEL_SIZE - 1.0f);
	const float cos_side = 1.0f - 2.0f * at.x * at.x;
	const float mu = max(at.y * at.y, 1e-4f);
	const float t = lerp(DA_SKY_MODEL_LOWEST, 1.0f, at.z);
	const float height = 0.5f * DA_AIR_PI * t * abs(t);
	const float3 to_sun = float3(cos(height), sin(height), 0.0f);
	const float3 dir = float3(sqrt(1.0f - mu * mu) * cos_side, mu, sqrt((1.0f - mu * mu) * saturate(1.0f - cos_side * cos_side)));

	const float r = DA_AIR_GROUND + 0.1f;
	bool ground;
	const float path = da_air_path(r, mu, ground);
	const float cos_t = dot(dir, to_sun);
	const float molecules = da_air_molecules_phase(cos_t), haze = da_air_haze_phase(cos_t);

	float3 light = 0.0f, through = 1.0f;
	float before = 0.0f;
	[loop] for (uint i = 0; i < STEPS; ++i)
	{
		const float s = float(i + 1) / STEPS;
		const float next = path * s * s, len = next - before;
		const float3 p = float3(0.0f, r, 0.0f) + dir * (0.5f * (before + next));
		before = next;
		const float rp = length(p), mu_sun = dot(p, to_sun) / rp;
		const DaAir air = da_air_at(rp - DA_AIR_GROUND);
		const float3 step_through = exp(-air.extinction * len);
		const float2 many = float2(mu_sun * 0.5f + 0.5f, (rp - DA_AIR_GROUND) / (DA_AIR_TOP - DA_AIR_GROUND));
		const float3 multiple = s_sky_multiple.SampleLevel(smp_rtlinear, (many * 31.0f + 0.5f) / 32.0f, 0).rgb;
		const float3 lit = da_air_sun(rp, mu_sun) * (air.molecules * molecules + air.haze * haze) +
			multiple * (air.molecules + air.haze);
		light += through * lit * (1.0f - step_through) / max(air.extinction, 1e-7f);
		through *= step_through;
	}
	u_sky_light[id] = float4(light + NIGHT, 0.0f);
}
