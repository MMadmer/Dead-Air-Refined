// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The maths of the impostors (docs/dead-air/CLUSTERS.md "Impostors"): what a model's parts say of its shape, the choice
// between the views and the shell, the places of the atlas (da_impostors.cpp; r3\da_impostor_card.h reads the pictures by
// the same rules). Plain numbers only: src/tests/impostor_tests.cpp proves it.
#pragma once

#include <algorithm>
#include <bit>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <span>

#include "xrCore/Tuning.h"

#include "../../../../packaging/dead-air-x64/compatibility/gamedata/shaders/r3/da_impostor.h"

namespace xray::render
{
// configs\engine\impostors.ltx
struct ImpostorShapes
{
    float face_relief, face_along, face_filled, edge;

    void Read(const Tuning::Section& in)
    {
        in(face_relief, "face_relief"); // (three texels of a shell's picture)
        in(face_along, "face_along", 0.f, 1.f);
        in(face_filled, "face_filled");
        in(edge, "edge");
    }
};
inline const Tuning::Table<ImpostorShapes> g_impostor_shapes{"engine_impostors_shape"};

// The box round the vertices of a mesh and what lies along its faces.
struct ImpostorHull
{
    float low[3]{FLT_MAX, FLT_MAX, FLT_MAX}, high[3]{-FLT_MAX, -FLT_MAX, -FLT_MAX};
    float reach{}; // of the vertices from the middle of the box
    float faces[DA_IMPOSTOR_WALLS]{}; // the area that lies along each and looks out of it, as da_impostor_wall counts them

    [[nodiscard]] bool empty() const { return low[0] > high[0]; }
    [[nodiscard]] float middle(int axis) const { return 0.5f * (low[axis] + high[axis]); }
    [[nodiscard]] float size(int axis) const { return high[axis] - low[axis]; }
    [[nodiscard]] float longest() const { return std::max({size(0), size(1), size(2)}); }
    void take(const float* p)
    {
        for (int axis = 0; axis < 3; ++axis)
        {
            low[axis] = std::min(low[axis], p[axis]);
            high[axis] = std::max(high[axis], p[axis]);
        }
    }
};

// positions: three floats a vertex; the front of a triangle is the side it runs clockwise on.
inline ImpostorHull impostor_hull(const float* positions, uint32_t vertices, const uint16_t* indices, uint32_t corners)
{
    ImpostorHull hull;
    for (uint32_t i = 0; i < vertices; ++i)
        hull.take(positions + size_t(i) * 3);
    if (hull.empty())
        return hull;
    for (uint32_t i = 0; i < vertices; ++i)
    {
        const float* p = positions + size_t(i) * 3;
        hull.reach = std::max(hull.reach, std::hypot(p[0] - hull.middle(0), p[1] - hull.middle(1), p[2] - hull.middle(2)));
    }

    const float relief = hull.longest() * g_impostor_shapes->face_relief, along = g_impostor_shapes->face_along;
    for (uint32_t i = 0; i + 2 < corners; i += 3)
    {
        const float* p[3];
        for (int k = 0; k < 3; ++k)
            p[k] = positions + size_t(indices[i + k]) * 3;
        float u[3], v[3];
        for (int axis = 0; axis < 3; ++axis)
        {
            u[axis] = p[1][axis] - p[0][axis];
            v[axis] = p[2][axis] - p[0][axis];
        }
        const float normal[3]{u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
        const float twice = std::hypot(normal[0], normal[1], normal[2]);
        for (int axis = 0; axis < 3; ++axis)
        {
            if (std::abs(normal[axis]) <= along * twice)
                continue;
            const bool low_side = normal[axis] < 0.f;
            const float face = low_side ? hull.low[axis] : hull.high[axis];
            if (std::all_of(p, p + 3, [&](const float* at) { return std::abs(at[axis] - face) <= relief; }))
                hull.faces[axis * 2 + int(low_side)] += 0.5f * std::abs(normal[axis]);
        }
    }
    return hull;
}

// The hull of a model of several meshes.
inline ImpostorHull impostor_join(std::span<const ImpostorHull> parts)
{
    ImpostorHull hull;
    for (const ImpostorHull& part : parts)
    {
        if (part.empty())
            continue;
        hull.take(part.low);
        hull.take(part.high);
    }
    if (hull.empty())
        return hull;
    const float relief = hull.longest() * g_impostor_shapes->face_relief;
    for (const ImpostorHull& part : parts)
    {
        if (part.empty())
            continue;
        const float apart = std::hypot(
            part.middle(0) - hull.middle(0), part.middle(1) - hull.middle(1), part.middle(2) - hull.middle(2));
        hull.reach = std::max(hull.reach, apart + part.reach);
        for (int axis = 0; axis < 3; ++axis)
        {
            if (hull.high[axis] - part.high[axis] <= relief)
                hull.faces[axis * 2] += part.faces[axis * 2];
            if (part.low[axis] - hull.low[axis] <= relief)
                hull.faces[axis * 2 + 1] += part.faces[axis * 2 + 1];
        }
    }
    hull.reach = std::min(hull.reach, 0.5f * std::hypot(hull.size(0), hull.size(1), hull.size(2)));
    return hull;
}

// What the pictures of a model are taken of.
struct ImpostorShape
{
    bool shell{};
    float middle[3]{}, half[3]{};
    float radius{};

    // Half the side of a picture.
    [[nodiscard]] float extent() const { return shell ? std::max({half[0], half[1], half[2]}) : radius; }
};

// A model whose walls and roof fill the faces of its box gets a shell, any other one views from all sides.
inline ImpostorShape impostor_shape(const ImpostorHull& hull)
{
    constexpr int kFloor = 3;

    ImpostorShape shape;
    const float longest = std::max(hull.longest(), 1e-4f);
    shape.radius = std::max(hull.reach, 0.5f * longest);
    shape.shell = true;
    for (int axis = 0; axis < 3; ++axis)
    {
        shape.middle[axis] = hull.middle(axis);
        // (A ray needs a box with an inside.)
        shape.half[axis] = std::max(0.5f * hull.size(axis), 0.005f * longest);
        const float across = hull.size((axis + 1) % 3), along = hull.size((axis + 2) % 3);
        if (std::min(across, along) <= g_impostor_shapes->edge * longest)
            continue;
        for (int side = 0; side < 2; ++side)
        {
            const int wall = axis * 2 + side;
            if (wall != kFloor && hull.faces[wall] < g_impostor_shapes->face_filled * across * along)
                shape.shell = false;
        }
    }
    return shape;
}

// How the pictures of an impostor lie beside each other; side: of a picture in the atlas, in texels.
struct ImpostorSheet
{
    int columns, rows, side;
};

constexpr ImpostorSheet impostor_sheet(bool shell)
{
    return shell ? ImpostorSheet{DA_IMPOSTOR_WALL_COLUMNS, DA_IMPOSTOR_PLACE_H / DA_IMPOSTOR_WALL, DA_IMPOSTOR_WALL} :
                   ImpostorSheet{DA_IMPOSTOR_GRID, DA_IMPOSTOR_GRID, DA_IMPOSTOR_VIEW};
}
static_assert(DA_IMPOSTOR_WALL * DA_IMPOSTOR_WALL_COLUMNS == DA_IMPOSTOR_PLACE_W);
static_assert(DA_IMPOSTOR_VIEW * DA_IMPOSTOR_GRID == DA_IMPOSTOR_PLACE_W && DA_IMPOSTOR_PLACE_W == 2 * DA_IMPOSTOR_PLACE_H);
static_assert(DA_IMPOSTOR_PLACE_W * DA_IMPOSTOR_COLUMNS == DA_IMPOSTOR_SIDE);
static_assert(DA_IMPOSTOR_PLACE_H * DA_IMPOSTOR_PLACES / DA_IMPOSTOR_COLUMNS == DA_IMPOSTOR_SIDE);

// The places of the atlas: a shell takes one, the views an even one and the next.
class ImpostorPlaces
{
    static constexpr int kPairs = DA_IMPOSTOR_PLACES / 2;
    uint8_t m_taken[kPairs]{}; // a bit a place

public:
    // -1 when there is no room.
    int take(bool pair)
    {
        const auto first = [this](auto&& suits) { return int(std::find_if(m_taken, m_taken + kPairs, suits) - m_taken); };
        // A single one goes beside another first: the pairs stay whole for the views.
        int at = pair ? kPairs : first([](uint8_t bits) { return bits == 1 || bits == 2; });
        if (at == kPairs)
            at = first([](uint8_t bits) { return bits == 0; });
        if (at == kPairs)
            return -1;
        const int half = !pair && m_taken[at] == 1 ? 1 : 0;
        m_taken[at] |= uint8_t(pair ? 3 : 1 << half);
        return at * 2 + half;
    }
    void give(int place, bool pair) { m_taken[place / 2] &= uint8_t(pair ? 0 : ~(1 << (place & 1))); }
    [[nodiscard]] int taken() const
    {
        int count = 0;
        for (const uint8_t bits : m_taken)
            count += std::popcount(bits);
        return count;
    }
};
} // namespace xray::render
