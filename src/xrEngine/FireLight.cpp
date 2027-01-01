// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "FireLight.h"

#include "xrCore/Tuning.h"

#include <array>

namespace
{
// How the light of an open fire burns (configs\engine\fire_light.ltx).
struct OpenFire
{
    float puff, turbulence, drift;
    std::array<float, 3> octaves;
    float octave_falls, rise, sway, puff_wanders, puff_wander_rate;
    Fvector2 puff_strength;
    float puff_strength_rate, drift_rate, unsettled;
    Fvector2 brightness;
    float warmth, turbulence_lifts, sway_rate_x, sway_rate_z, green, blue;

    void Read(const Tuning::Section& in)
    {
        in(puff, "puff");
        in(turbulence, "turbulence", EPS);
        in(drift, "drift", EPS);
        in(octaves, "octaves");
        in(octave_falls, "octave_falls", 0.f);
        in(rise, "rise");
        in(sway, "sway");
        in(puff_wanders, "puff_wanders");
        in(puff_wander_rate, "puff_wander_rate");
        in(puff_strength, "puff_strength");
        in(puff_strength_rate, "puff_strength_rate");
        in(drift_rate, "drift_rate");
        in(unsettled, "unsettled");
        in(brightness, "brightness", 0.f, 100.f);
        in(warmth, "warmth");
        in(turbulence_lifts, "turbulence_lifts");
        in(sway_rate_x, "sway_rate_x");
        in(sway_rate_z, "sway_rate_z");
        in(green, "green");
        in(blue, "blue");
    }
};
const Tuning::Table<OpenFire> g_open_fire{"engine_fire_light"};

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
    const OpenFire& fire = *g_open_fire;
    seed = mix(seed + 0x51ed27u);
    const float d = std::max(diameter, 0.1f);
    const float puff_hz = 1.5f / std::sqrt(d);

    // The puffing: a quasi-periodic swell, its period wandering and each puff of its own strength. The
    // second harmonic makes the flame grow slower than it collapses, as a pinched-off top does.
    const float phase = PI_MUL_2 * puff_hz * time + fire.puff_wanders * noise(time * fire.puff_wander_rate, seed ^ 0x1u);
    // (over its peak, 1.307: the puff swings by its share at most)
    const float wave = (std::sin(phase) + 0.35f * std::sin(2.f * phase + 0.8f)) / 1.307f;
    const auto& [least, more] = fire.puff_strength;
    const float puff = fire.puff * (least + more * noise(time * fire.puff_strength_rate, seed ^ 0x2u)) * wave;

    float turbulence = 0.f, weight = 1.f, total = 0.f;
    for (u32 o = 0; o < fire.octaves.size(); ++o)
    {
        turbulence += weight * noise(time * fire.octaves[o], seed ^ (0x10u + o));
        total += weight;
        weight *= fire.octave_falls;
    }
    turbulence *= fire.turbulence / total;

    // The slow drift: the fuel settling, a breath of air. Its low swings also unsettle the flame, which flickers harder
    // while it is drawn down.
    const float drift = fire.drift * noise(time * fire.drift_rate, seed ^ 0x3u);
    const float unsettled = 1.f + fire.unsettled * std::max(0.f, -drift / fire.drift);

    FireLightState s;
    s.brightness = clampr(1.f + puff + turbulence * unsettled + drift, fire.brightness.x, fire.brightness.y);
    s.reach = std::sqrt(s.brightness);
    s.warmth = clampr((s.brightness - 1.f) * fire.warmth, -1.f, 1.f);
    s.offset.set(fire.sway * d * noise(time * fire.sway_rate_x, seed ^ 0x4u),
        fire.rise * d * (wave + turbulence / fire.turbulence * fire.turbulence_lifts),
        fire.sway * d * noise(time * fire.sway_rate_z, seed ^ 0x5u));
    return s;
}

void FireLightTint(Fcolor& color, const FireLightState& state)
{
    // A brighter flame burns hotter and yellower, a dimmer one redder: green and blue move more than red.
    color.r *= state.brightness;
    color.g *= state.brightness * (1.f + g_open_fire->green * state.warmth);
    color.b *= state.brightness * (1.f + g_open_fire->blue * state.warmth);
}
