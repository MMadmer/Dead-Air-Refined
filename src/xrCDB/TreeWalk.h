// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// The way of a ray or a box down the tree over a model's triangles. xrCDB.h has it for the rest of the engine: COLLIDER,
// ray_visit and ray_nearest.

#include <cstddef>
#include <cstdint>

#include "xrCore/Simd/Kernels.h"

namespace CDB
{
// Up to eight branches, each a node or one triangle, and their boxes on a grid of 255 steps an axis over the node's own.
struct alignas(64) Node
{
    static constexpr std::uint32_t most = 8; // branches

    std::uint32_t branch[most]; // a node's number or a triangle's, times two, plus one for a triangle
    float origin[3];
    float step[3];
    std::uint8_t lo[3][most]; // by the axis and the branch
    std::uint8_t hi[3][most];
    std::uint32_t there; // a bit for every branch there is
    std::uint32_t unused[5];
};
static_assert(sizeof(Node) == 128);

// The parts a branch of the tree is cut into one after the other, at most: the builder halves one that is this deep by its
// count.
inline constexpr std::uint32_t kDeepest = 200;

// Triangles whose boxes are met, by their numbers. False: enough of them.
using TakeTriangles = bool(void* taker, const std::uint32_t* numbers, std::uint32_t count);
// The same for one of them: how far to look on.
using TakeNearest = float(void* taker, std::uint32_t number);
} // namespace CDB

struct TreeWalkKernels
{
    static constexpr std::uint32_t HELD = 64;

    // In the order of the tree, no more than `together` (HELD at most) at a time. Of a ray `inverse` is one by its direction.
    // Of the triangles only the place counts: they are fetched ahead for the one who takes their numbers.
    void (*ray)(const CDB::Node* nodes, const std::uint32_t (*triangles)[4], const float* start, const float* inverse,
        float range, std::uint32_t together, void* taker, CDB::TakeTriangles* take);
    void (*box)(const CDB::Node* nodes, const std::uint32_t (*triangles)[4], const float* low, const float* high,
        std::uint32_t together, void* taker, CDB::TakeTriangles* take);
    // The closest box first: those behind what has been taken are never opened.
    void (*nearest)(const CDB::Node* nodes, const std::uint32_t (*triangles)[4], const float* start, const float* inverse,
        float range, void* taker, CDB::TakeNearest* take);
};
XR_KERNELS_TO_AVX2(TreeWalkKernels, tree_walk)
