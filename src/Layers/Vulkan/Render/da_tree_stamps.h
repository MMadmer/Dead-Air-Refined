// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The maths of the plants' shadow pictures (docs/dead-air/TREES.md "Shadows as cards"): the box a template's pictures hold
// and the matrix that carries its mesh into a tile of the atlas (da_trees.cpp stamps_bake; r3\da_tree_stamp.vs stands the
// cards by the same rule). Plain numbers only: src/tests/stamp_tests.cpp proves it.
#pragma once

#include <algorithm>
#include <cmath>

#include "../../../../packaging/dead-air-x64/compatibility/gamedata/shaders/r3/da_tree_stamp.h"

namespace xray::render
{
// What a template's pictures hold (model metres): `reach` across the trunk's axis both ways, before and behind it too;
// from `low` to `high` on the upright plane through it, where the light has carried the mesh.
struct StampBox
{
    float reach{}, low{}, high{};
};

// breadth: the farthest the mesh stands from its axis along any of eight ways an eighth of a turn apart; low, high: its
// lowest and highest points; leaf: how far its grown leaves may stick out of those; rise: the tangent of the sun's height
// in the model's space.
inline StampBox stamp_box(float breadth, float low, float high, float leaf, float rise)
{
    // (Between two of the eight ways the mesh reaches at most 1 / cos 22.5 degrees of the farther one.)
    constexpr float kBetween = 1.0824f, kMargin = 0.1f;
    const float reach = breadth * kBetween + leaf + kMargin, spare = leaf + kMargin + reach * rise;
    return {reach, low - spare, high + spare};
}

// A point of the model into view `view` of a template (the sun `view` / DA_STAMP_VIEWS of a turn from +x towards +z) at
// tile `tile` of an atlas of width by height texels: the rows of its clip place.
inline void stamp_rows(const StampBox& box, float rise, unsigned view, unsigned tile, float width, float height, float (&rows)[12])
{
    const float turn = 6.2831853f * float(view) / float(DA_STAMP_VIEWS), ax = std::cos(turn), az = std::sin(turn);
    const float sx = float(DA_STAMP_W) / box.reach / width, sy = 2.f * float(DA_STAMP_H) / (box.high - box.low) / height;
    const float middle = (float(tile % DA_STAMP_ROW) + 0.5f) * float(DA_STAMP_W) * 2.f / width - 1.f;
    const float top = 1.f - float(tile / DA_STAMP_ROW) * float(DA_STAMP_H) * 2.f / height;
    const float near_k = 0.5f / box.reach;
    const float out[12] = {-az * sx, 0.f, ax * sx, middle,
        -ax * rise * sy, sy, -az * rise * sy, top - box.high * sy,
        -ax * near_k, 0.f, -az * near_k, 0.5f};
    std::copy(std::begin(out), std::end(out), std::begin(rows));
}
} // namespace xray::render
