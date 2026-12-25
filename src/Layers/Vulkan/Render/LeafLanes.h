// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

// Sixty-four leaves of a sector's static geometry side by side (LeafGroup.h) against a view's opening and a camera.

#include <cstdint>

#include "xrCore/Simd/Kernels.h"

namespace xray::render
{
struct alignas(16) LeafLanes
{
    static constexpr std::uint32_t Size = 64;

    float x[Size], y[Size], z[Size], radius[Size];
    float box_centre[3][Size], box_half[3][Size];
    float reach[Size]; // squared; how far its bulk is worth drawing
    float bulk[Size]; // the radius its size on the screen is judged by
};

// A plane of the opening.
struct LeafSide
{
    float normal[3], distance;
    float size[3]; // of the normal's components
};

struct LeafMeasure
{
    float camera[3];
    float nothing; // what a squared distance is never below
    float zoom, least; // LeafDistance
    float band; // how much further, squared, a leaf goes that was drawn before
};

struct LeafKernels
{
    // Those of the wanted that none of the planes leaves outside, by their spheres and boxes.
    std::uint64_t (*seen)(const LeafLanes& leaves, const LeafSide* const* sides, std::uint32_t count, std::uint64_t wanted);
    // Those near enough and large enough on the screen.
    std::uint64_t (*measure)(const LeafLanes& leaves, const LeafMeasure& by, std::uint64_t drawn);
};
} // namespace xray::render
XR_KERNELS(xray::render::LeafKernels, leaves)
