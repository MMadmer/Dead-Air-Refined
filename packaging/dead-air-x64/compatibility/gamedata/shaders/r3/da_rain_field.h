#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#ifndef DA_RAIN_FIELD_H
#define DA_RAIN_FIELD_H

#include "da_lattice.h"

// The cells of the cloud deck and the rain that falls from them - one arithmetic for the shaders and the engine
// (env/RainField.h, docs/dead-air/WEATHER.md, "What falls"): the shower stands under the cloud the player sees.
//
// Scalar arguments and no <angle brackets>, for the reasons of da_lattice.h.

#ifdef __cplusplus
#define DA_RAIN_FLOOR(x) floorf(x)
#else
#define DA_RAIN_FLOOR(x) floor(x)
#endif

// The metres of the deck to a unit of the noise.
#define DA_CLOUD_CELL 2200.0f
// The share of the sky over which a shower goes from its edge to its full strength.
#define DA_RAIN_EDGE 0.25f

DA_LAT_FUNC float da_cloud_octave(float x, float z)
{
    const float ix = DA_RAIN_FLOOR(x);
    const float iz = DA_RAIN_FLOOR(z);
    const float fx = x - ix;
    const float fz = z - iz;
    const float sx = fx * fx * (3.0f - 2.0f * fx);
    const float sz = fz * fz * (3.0f - 2.0f * fz);
    const float a = da_lattice_hash(ix, iz, 5u);
    const float b = da_lattice_hash(ix + 1.0f, iz, 5u);
    const float c = da_lattice_hash(ix, iz + 1.0f, 5u);
    const float d = da_lattice_hash(ix + 1.0f, iz + 1.0f, 5u);
    const float first = a + (b - a) * sx;
    const float second = c + (d - c) * sx;
    return first + (second - first) * sz;
}

// Three octaves, rotated between them so the lattice never shows: 0..1.
DA_LAT_FUNC float da_cloud_noise(float x, float z)
{
    const float x2 = (0.8f * x + 0.6f * z) * 2.03f + 17.0f;
    const float z2 = (0.8f * z - 0.6f * x) * 2.03f + 17.0f;
    const float x3 = (0.8f * x2 + 0.6f * z2) * 2.03f + 17.0f;
    const float z3 = (0.8f * z2 - 0.6f * x2) * 2.03f + 17.0f;
    return (0.5f * da_cloud_octave(x, z) + 0.25f * da_cloud_octave(x2, z2) + 0.125f * da_cloud_octave(x3, z3)) * (1.0f / 0.875f);
}

// The share of the sky with less cloud than the noise says here, 0..1: the smoothest quintic over the noise's own spread
// is within 0.006 of its distribution.
DA_LAT_FUNC float da_rain_quantile(float n)
{
    const float x = (n - 0.135f) * (1.0f / 0.73f);
    const float t = x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x);
    return t * t * t * (t * (6.0f * t - 15.0f) + 10.0f);
}

// The rain where the share of the sky with less cloud is u: none up to `dry`, `top` beyond the shower's edge.
DA_LAT_FUNC float da_rain_share(float u, float dry, float top)
{
    const float x = (u - dry) * (1.0f / DA_RAIN_EDGE);
    const float t = x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x);
    return top * t * t * (3.0f - 2.0f * t);
}

#endif
