#pragma hlsl 2021
#include "da_sky_air.h"

// The light scattered more than once in the air of the sky's model, after Hillaire 2020: along x the cosine of the sun's
// height (-1..1), along y the height over the ground. The second scattering is gathered over the sphere, the ones after
// it follow as a geometric series.

RWTexture2D<float4> u_sky_multiple : register(u0);

static const float2 SIZE = 32.0f;
static const uint SIDE = 8;
static const uint STEPS = 20;

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
	const float2 at = float2(id.xy) / (SIZE - 1.0f);
	const float mu_sun = at.x * 2.0f - 1.0f;
	const float r = DA_AIR_GROUND + 0.01f + at.y * (DA_AIR_TOP - DA_AIR_GROUND - 0.02f);
	const float3 to_sun = float3(sqrt(1.0f - mu_sun * mu_sun), mu_sun, 0.0f);
	const float even = 1.0f / (4.0f * DA_AIR_PI);

	float3 second = 0.0f, again = 0.0f;
	[loop] for (uint k = 0; k < SIDE * SIDE; ++k)
	{
		const float mu = 1.0f - 2.0f * (float(k % SIDE) + 0.5f) / SIDE;
		const float turn = 2.0f * DA_AIR_PI * (float(k / SIDE) + 0.5f) / SIDE;
		const float3 dir = float3(sqrt(1.0f - mu * mu) * float2(cos(turn), sin(turn)), mu).xzy;
		bool ground;
		const float path = da_air_path(r, mu, ground), len = path / STEPS;
		float3 through = 1.0f;
		[loop] for (uint i = 0; i < STEPS; ++i)
		{
			const float3 p = float3(0.0f, r, 0.0f) + dir * ((i + 0.5f) * len);
			const float rp = length(p);
			const DaAir air = da_air_at(rp - DA_AIR_GROUND);
			const float3 step_through = exp(-air.extinction * len);
			const float3 scatters = air.molecules + air.haze;
			const float3 taken = through * (1.0f - step_through) / max(air.extinction, 1e-7f);
			second += taken * scatters * da_air_sun(rp, dot(p, to_sun) / rp) * even;
			again += taken * scatters;
			through *= step_through;
		}
		if (ground)
		{
			const float3 up = (float3(0.0f, r, 0.0f) + dir * path) / DA_AIR_GROUND;
			const float high = dot(up, to_sun);
			second += through * da_air_sun(DA_AIR_GROUND + 0.001f, high) * (saturate(high) * DA_AIR_ALBEDO / DA_AIR_PI);
		}
	}
	const float share = 1.0f / (SIDE * SIDE);
	u_sky_multiple[id.xy] = float4(second * share / (1.0f - again * share), 0.0f);
}
