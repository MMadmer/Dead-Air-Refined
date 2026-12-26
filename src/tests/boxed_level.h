// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A level made of boxes for the tests of who climbs, with the surfaces and the ground a way over it is looked for on.
#pragma once

#include "check.h"

#include "xrCore/_vector3d_ext.h"
#include "xrNav/SurfaceSearch.h"

#include <algorithm>
#include <functional>
#include <span>
#include <utility>
#include <vector>

namespace tests
{
inline constexpr float Crawler = .4f; // the radius of a body
inline constexpr size_t Roomy = 256u << 20;

using Faces = std::vector<Nav::SurfaceTriangle>;
using Source = std::function<Faces(const Fbox&)>;

// Makes what has been asked for. False: nothing has.
inline bool make_wanted(Nav::SurfaceSpace& space, const Source& level)
{
    xr_vector<u32> wanted;
    space.take_wanted(wanted);
    for (const u32 tile : wanted)
        space.adopt(tile, space.make(tile, level(space.box_of(tile))));
    return !wanted.empty();
}

// The search as the game goes on with it, frame by frame.
inline Nav::Outcome find_way(Nav::SurfaceSpace& space, const Source& level, const Nav::SurfaceFloor& floor,
    const Nav::SurfacePlace& from, const Nav::SurfacePlace& to, xr_vector<Nav::PathPoint>& line,
    const Nav::SurfaceTaste& taste = {}, double* const spent = nullptr)
{
    Nav::SurfaceSearch search;
    search.begin(space, floor, taste, from, to);
    Nav::Outcome outcome = Nav::Outcome::More;
    for (u32 slice = 0; outcome == Nav::Outcome::More && slice < 1000; ++slice)
    {
        make_wanted(space, level);
        const Stopwatch watch;
        outcome = search.go_on();
        if (spent)
            *spent += watch.ms();
    }
    line = search.line();
    return outcome;
}

// The ground of a level of boxes: nodes on the plane y = 0 wherever nothing stands on it.
class BoxedFloor final : public Nav::SurfaceFloor
{
public:
    static constexpr float Side = .7f;
    static constexpr s32 Row = 64;

    std::vector<bool> there = std::vector<bool>(size_t(Row) * Row, true);
    std::vector<bool> open = there;
    bool open_above{true};

    // No nodes there.
    void take(const Fvector& low, const Fvector& high)
    {
        for (u32 node = 0; node < there.size(); ++node)
            if (const Fvector place = place_of(node); place.x > low.x && place.x < high.x && place.z > low.z && place.z < high.z)
                there[node] = false;
    }

    bool holds(const u32 node) const override { return node < there.size() && there[node]; }
    u32 node_under(const Fvector& place) const override
    {
        const s32 x = iFloor(place.x / Side) + Row / 2, z = iFloor(place.z / Side) + Row / 2;
        return node_at(x, z);
    }
    Fvector place_of(const u32 node) const override
    {
        return {(float(node % Row) - Row / 2 + .5f) * Side, 0.f, (float(node / Row) - Row / 2 + .5f) * Side};
    }
    float height(u32, const Fvector&) const override { return 0.f; }
    Neighbours neighbours(const u32 node) const override
    {
        const s32 x = s32(node % Row), z = s32(node / Row);
        return {node_at(x - 1, z), node_at(x, z + 1), node_at(x + 1, z), node_at(x, z - 1)};
    }
    float cell() const override { return Side; }
    bool is_open(const u32 node) const override { return open[node]; }
    bool is_open_above(u32) const override { return open_above; }

    bool go_straight(const u32 from_node, const Fvector& from, const u32 to_node, const Fvector& to,
        xr_vector<Nav::PathPoint>& points) const override
    {
        const s32 pieces = std::max(s32(from.distance_to(to) / .1f), 1);
        u32 at = from_node;
        for (s32 i = 1; i <= pieces; ++i)
        {
            at = node_under(Fvector().lerp(from, to, float(i) / float(pieces)));
            if (at == None || !is_open(at))
                return false;
        }
        points.push_back({to, at, 0});
        return at == to_node;
    }

private:
    u32 node_at(const s32 x, const s32 z) const
    {
        const u32 node = u32(z * Row + x);
        return x >= 0 && x < Row && z >= 0 && z < Row && there[node] ? node : None;
    }
};

struct BoxedLevel
{
    Faces faces;
    BoxedFloor floor;
    Nav::SurfaceSpace space;
    const Source level = [this](const Fbox& box) {
        Faces inside;
        for (const Nav::SurfaceTriangle& face : faces)
        {
            Fbox bounds;
            bounds.invalidate();
            for (const Fvector& place : face)
                bounds.modify(place);
            if (bounds.intersect(box))
                inside.push_back(face);
        }
        return inside;
    };

    explicit BoxedLevel(const float radius = Crawler, const size_t room = Roomy) : space(all(), radius, room) {}

    static Fbox all()
    {
        Fbox box;
        box.set(-22.f, -1.f, -22.f, 22.f, 12.f, 22.f);
        return box;
    }

    // Its faces look out of it, or into it.
    void box(const Fvector& low, const Fvector& high, const bool inside_out = false)
    {
        const auto corner = [&](const u32 i) {
            return Fvector{i & 1 ? high.x : low.x, i & 2 ? high.y : low.y, i & 4 ? high.z : low.z};
        };
        const Fvector middle = (low + high) * .5f;
        constexpr u32 sides[6][4]{{0, 1, 3, 2}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 3, 7, 5}};
        for (const auto& [a, b, c, d] : sides)
        {
            const u32 halves[2][3]{{a, b, c}, {a, c, d}};
            for (const auto& [i, j, k] : halves)
            {
                Nav::SurfaceTriangle face{corner(i), corner(j), corner(k)};
                const bool out = Fvector().mknormal(face[0], face[1], face[2]).dotproduct(face[0] - middle) > 0.f;
                if (out == inside_out)
                    std::swap(face[1], face[2]);
                faces.push_back(face);
            }
        }
    }
    void ground()
    {
        constexpr Fvector corners[]{{-22.f, 0.f, -22.f}, {-22.f, 0.f, 22.f}, {22.f, 0.f, 22.f}, {22.f, 0.f, -22.f}};
        faces.push_back({corners[0], corners[1], corners[2]});
        faces.push_back({corners[0], corners[2], corners[3]});
    }
    // What stands on the ground: nobody walks there.
    void building(const Fvector& low, const Fvector& high)
    {
        box(low, high);
        floor.take(low - Fvector{Crawler, 0.f, Crawler}, high + Fvector{Crawler, 0.f, Crawler});
    }

    Nav::Outcome find(const Nav::SurfacePlace& from, const Nav::SurfacePlace& to, xr_vector<Nav::PathPoint>& line,
        const Nav::SurfaceTaste& taste = {})
    {
        return find_way(space, level, floor, from, to, line, taste);
    }
};
} // namespace tests
