// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A value noise on the plane, a pure function of the place: a hash of whole numbers at the corners of the lattice, a smooth
// step between them.
#pragma once

#include "xrCore/xr_types.h"

#include <cmath>

namespace lattice
{
// The hash of a corner, 24 bits. The ice of the water is drawn by the same one (da_ice_hash in r3\da_snow_ice.h).
constexpr u32 bits(int x, int z, u32 seed = 0)
{
    u32 v = u32(x) * 0x8da6b343u ^ u32(z) * 0xd8163841u ^ seed;
    v ^= v >> 15;
    v *= 0x2c1b3c6du;
    v ^= v >> 12;
    v *= 0x297a2d39u;
    v ^= v >> 15;
    return v >> 8;
}

// corner(x, z): what the noise is at a corner.
template <typename Corner>
float value_noise(float x, float z, const Corner& corner)
{
    const float fx = std::floor(x), fz = std::floor(z);
    const int ix = int(fx), iz = int(fz);
    float tx = x - fx, tz = z - fz;
    tx = tx * tx * (3.f - 2.f * tx);
    tz = tz * tz * (3.f - 2.f * tz);
    const float a = corner(ix, iz) + (corner(ix + 1, iz) - corner(ix, iz)) * tx;
    const float b = corner(ix, iz + 1) + (corner(ix + 1, iz + 1) - corner(ix, iz + 1)) * tx;
    return a + (b - a) * tz;
}
} // namespace lattice
