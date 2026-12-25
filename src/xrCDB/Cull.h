// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// Many bounds against one frustum at once. Frustum.h has it for the rest of the engine: CFrustum::see.

#include <cstdint>

#include "xrCore/Simd/Kernels.h"

// Sixteen boxes side by side: the x of all, the y of all, the z of all.
struct alignas(64) CullBoxes
{
    static constexpr std::uint32_t COUNT = 16;
    float low[3][COUNT];
    float high[3][COUNT];
};

struct CullKernels
{
    // A bit for every box that is not wholly behind one of the planes, which are x, y, z and d in a row.
    std::uint32_t (*boxes)(const float* planes, std::uint32_t count, const CullBoxes& boxes);
};
XR_KERNELS(CullKernels, cull)
