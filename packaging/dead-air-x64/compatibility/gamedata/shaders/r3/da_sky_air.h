#ifndef DA_SKY_AIR_H_INCLUDED
#define DA_SKY_AIR_H_INCLUDED

// The air of the sky's model (da_sky_model.h), after Hillaire 2020: molecules, a continental haze and ozone round a
// spherical planet, in kilometres, for red, green and blue light of 680, 550 and 440 nm. The sun shines with a white
// light of one.

static const float DA_AIR_GROUND = 6360.0f;
static const float DA_AIR_TOP = 6460.0f;
static const float DA_AIR_PI = 3.14159265f;

static const float3 DA_AIR_MOLECULES = float3(0.005802f, 0.013558f, 0.033100f);
static const float DA_AIR_MOLECULES_HEIGHT = 8.0f;
// An optical depth of 0.12 at 550 nm (the clear days of Polesia), a tenth of it absorbed, growing toward the blue by
// Angstrom's exponent of 1.3.
static const float3 DA_AIR_HAZE = float3(0.076f, 0.1f, 0.134f);
static const float DA_AIR_HAZE_SCATTERS = 0.9f;
static const float DA_AIR_HAZE_HEIGHT = 1.2f;
static const float DA_AIR_HAZE_FORWARD = 0.72f;
// A tent 15 km to either side of its middle.
static const float3 DA_AIR_OZONE = float3(0.000650f, 0.001881f, 0.000085f);
static const float DA_AIR_OZONE_MIDDLE = 25.0f;
static const float DA_AIR_OZONE_REACH = 15.0f;
// What the ground gives back of the light on it: forests and fields.
static const float DA_AIR_ALBEDO = 0.15f;

struct DaAir
{
	float3 molecules; // what a kilometre scatters
	float3 haze;
	float3 extinction;
};

DaAir da_air_at(float height)
{
	const float haze = exp(-height / DA_AIR_HAZE_HEIGHT);
	const float ozone = saturate(1.0f - abs(height - DA_AIR_OZONE_MIDDLE) / DA_AIR_OZONE_REACH);
	DaAir a;
	a.molecules = DA_AIR_MOLECULES * exp(-height / DA_AIR_MOLECULES_HEIGHT);
	a.haze = DA_AIR_HAZE * (DA_AIR_HAZE_SCATTERS * haze);
	a.extinction = a.molecules + DA_AIR_HAZE * haze + DA_AIR_OZONE * ozone;
	return a;
}

float da_air_molecules_phase(float cos_t)
{
	return 3.0f / (16.0f * DA_AIR_PI) * (1.0f + cos_t * cos_t);
}

float da_air_haze_phase(float cos_t)
{
	const float g = DA_AIR_HAZE_FORWARD, gg = g * g;
	return 3.0f / (8.0f * DA_AIR_PI) * (1.0f - gg) * (1.0f + cos_t * cos_t) /
		((2.0f + gg) * pow(1.0f + gg - 2.0f * g * cos_t, 1.5f));
}

// The way from a point at r of the planet's middle to the sphere of this radius, along a direction whose cosine to the
// upright is mu: below zero where the ray misses it. `far` asks for the way out of the sphere.
float da_air_way(float r, float mu, float sphere, bool far)
{
	const float d = r * r * (mu * mu - 1.0f) + sphere * sphere;
	if (d < 0.0f)
		return -1.0f;
	return -r * mu + (far ? sqrt(d) : -sqrt(d));
}

// How far a ray goes through the air: to its edge or to the ground, and which of the two.
float da_air_path(float r, float mu, out bool ground)
{
	const float down = da_air_way(r, mu, DA_AIR_GROUND, false);
	ground = down > 0.0f;
	return ground ? down : da_air_way(r, mu, DA_AIR_TOP, true);
}

// What is left of the sun's light at a point, none of it in the planet's shadow. The steps grow with the way: the air is
// dense at its start.
float3 da_air_sun(float r, float mu)
{
	bool ground;
	const float path = da_air_path(r, mu, ground);
	if (ground)
		return 0.0f;
	static const uint steps = 24;
	float3 depth = 0.0f;
	float before = 0.0f;
	[loop] for (uint i = 0; i < steps; ++i)
	{
		const float s = float(i + 1) / steps;
		const float at = path * s * s;
		const float t = 0.5f * (before + at);
		depth += da_air_at(sqrt(r * r + t * t + 2.0f * r * mu * t) - DA_AIR_GROUND).extinction * (at - before);
		before = at;
	}
	return exp(-depth);
}

#endif
