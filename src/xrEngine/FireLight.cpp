// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "FireLight.h"

namespace
{
// How deep each part of the flicker swings the light, as a share of its mean. Together they keep the light within
// about a quarter of its mean most of the time and let it dip or flare by a third now and then.
constexpr float kPuff = 0.13f;
constexpr float kTurbulence = 0.09f;
constexpr float kDrift = 0.06f;
// The turbulence's octaves (Hz), out of step with each other and with the puffing, each half as strong as the one
// before: the fall of a fire's flicker towards its highest frequencies.
constexpr float kOctaves[] = {3.1f, 6.3f, 12.7f};
// How far the light's centre moves: up and down with the flame's height, sideways as the flame sways, m per metre of
// the bed.
constexpr float kRise = 0.14f, kSway = 0.06f;

u32 mix(u32 x)
{
    x ^= x >> 16;
    x *= 0x7feb352dU;
    x ^= x >> 15;
    x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}

// Smooth value noise, -1..1, one random value a whole unit of `x`.
float noise(float x, u32 seed)
{
    const float cell = std::floor(x);
    const float f = x - cell;
    const s32 i = s32(cell);
    const auto at = [seed](s32 n) { return float(mix(u32(n) * 0x9e3779b9U ^ seed)) * (2.f / 4294967295.f) - 1.f; };
    const float s = f * f * f * (f * (f * 6.f - 15.f) + 10.f);
    return at(i) + (at(i + 1) - at(i)) * s;
}
} // namespace

FireLightState FireLight(float time, u32 seed, float diameter)
{
    seed = mix(seed + 0x51ed27u);
    const float d = std::max(diameter, 0.1f);
    const float puff_hz = 1.5f / std::sqrt(d);

    // The puffing: a quasi-periodic swell, its period wandering by a fifth and each puff of its own strength. The
    // second harmonic makes the flame grow slower than it collapses, as a pinched-off top does.
    const float phase = PI_MUL_2 * puff_hz * time + 2.2f * noise(time * 0.6f, seed ^ 0x1u);
    // (over its peak, 1.307: the puff swings by kPuff at most)
    const float wave = (std::sin(phase) + 0.35f * std::sin(2.f * phase + 0.8f)) / 1.307f;
    const float puff = kPuff * (0.65f + 0.35f * noise(time * 0.35f, seed ^ 0x2u)) * wave;

    float turbulence = 0.f, weight = 1.f, total = 0.f;
    for (u32 o = 0; o < std::size(kOctaves); ++o)
    {
        turbulence += weight * noise(time * kOctaves[o], seed ^ (0x10u + o));
        total += weight;
        weight *= 0.5f;
    }
    turbulence *= kTurbulence / total;

    // The slow drift: the fuel settling, a breath of air. Its low swings also unsettle the flame, which flickers harder
    // while it is drawn down.
    const float drift = kDrift * noise(time * 0.23f, seed ^ 0x3u);
    const float unsettled = 1.f + 0.6f * std::max(0.f, -drift / kDrift);

    FireLightState s;
    s.brightness = clampr(1.f + puff + turbulence * unsettled + drift, 0.45f, 1.6f);
    s.reach = std::sqrt(s.brightness);
    s.warmth = clampr((s.brightness - 1.f) * 2.5f, -1.f, 1.f);
    s.offset.set(kSway * d * noise(time * 1.7f, seed ^ 0x4u), kRise * d * (wave + turbulence / kTurbulence * 0.3f),
        kSway * d * noise(time * 1.9f, seed ^ 0x5u));
    return s;
}

void FireLightTint(Fcolor& color, const FireLightState& state)
{
    // A brighter flame burns hotter and yellower, a dimmer one redder: green and blue move more than red.
    color.r *= state.brightness;
    color.g *= state.brightness * (1.f + 0.12f * state.warmth);
    color.b *= state.brightness * (1.f + 0.25f * state.warmth);
}
