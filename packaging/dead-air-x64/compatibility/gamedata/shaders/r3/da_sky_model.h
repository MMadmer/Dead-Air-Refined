#ifndef DA_SKY_MODEL_H_INCLUDED
#define DA_SKY_MODEL_H_INCLUDED

// The clear sky for every height of the sun, as shares of its own mean light (da_sky_model.cs and da_sky_shares.cs make it
// once): along x the turn from the sun's side to the opposite one, along y the height of the look above the horizon,
// along z the height of the sun from 18 degrees under the horizon to the zenith, the finer the closer to the horizon and
// to the sun.

static const float3 DA_SKY_MODEL_SIZE = float3(32.0f, 32.0f, 48.0f);
// The sun's height is 90 degrees times t |t|, with t from here to 1 (da_sky.cpp states the same).
static const float DA_SKY_MODEL_LOWEST = -0.4472136f;

// Where the table keeps a look: `side` is the sun's on the ground (x, z), `layer` its height's place in the table (0..1).
float3 da_sky_model_at(float3 dir, float2 side, float layer)
{
	const float flat_length = length(dir.xz);
	const float cos_side = flat_length > 1e-4f ? dot(dir.xz, side) / flat_length : 0.0f;
	const float3 at = float3(sqrt(saturate(0.5f - 0.5f * cos_side)), sqrt(saturate(dir.y)), layer);
	return (at * (DA_SKY_MODEL_SIZE - 1.0f) + 0.5f) / DA_SKY_MODEL_SIZE;
}

// The look into a sky's picture that the dome shows in a direction of the world: the dome is a box half as high as its
// picture, so the picture's horizon stands a quarter of the way up its side and nothing of the lower half is lost.
float3 da_sky_dome(float3 dir)
{
	const float side = max(abs(dir.x), abs(dir.z)), high = 2.0f * dir.y;
	return float3(dir.x, high >= side ? high : 2.0f * max(high, 0.0f) - side, dir.z);
}

#endif
