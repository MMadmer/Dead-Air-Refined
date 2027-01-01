// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "Foothold.h"

#include "Common/math/BallSweep.h"
#include "xrCore/Tuning.h"

#include <algorithm>
#include <cmath>

namespace Nav::Foothold
{
namespace
{
// configs\engine\climbing.ltx.
struct FootholdRules
{
    float clear, on_surface, bears_within, lands_within;

    void Read(const Tuning::Section& in)
    {
        in(clear, "clear", 0.f, 1.f);
        in(on_surface, "on_surface");
        in(bears_within, "bears_within");
        in(lands_within, "lands_within");
    }
};
const Tuning::Table<FootholdRules> g_foothold{"engine_climb_foothold"};

constexpr int Pieces = 16; // straight ones of a leap

Fvector middle(const SurfacePlace& place, const float radius) { return Fvector().mad(place.position, place.up, radius); }

bool has_room(const Level level, const Fvector& middle, const float radius)
{
    const float core = g_foothold->clear * radius;
    return std::none_of(level.begin(), level.end(), [&](const SurfaceTriangle& corners) {
        return BallSweep::distance_sqr(middle, corners) < _sqr(core);
    });
}
} // namespace

std::optional<SurfacePlace> nearest(const Level level, const Fvector& point, const float reach, const float radius)
{
    std::optional<SurfacePlace> found;
    float height_of_found = reach;
    for (const SurfaceTriangle& corners : level)
    {
        Fvector normal = Fvector().crossproduct(corners[1] - corners[0], corners[2] - corners[0]);
        const float size = normal.magnitude();
        if (size < EPS_S)
            continue;
        normal.mul(1.f / size);
        const float height = Fvector().sub(point, corners[0]).dotproduct(normal);
        if (std::abs(height) >= height_of_found)
            continue;
        const Fvector foot = Fvector().mad(point, normal, -height);
        if (BallSweep::distance_sqr(foot, corners) > EPS)
            continue;

        const float side = height < -g_foothold->on_surface ? -1.f : 1.f;
        const SurfacePlace place{foot, Fvector().mul(normal, side)};
        if (!has_room(level, middle(place, radius), radius))
            continue;
        found = place;
        height_of_found = std::abs(height);
    }
    return found;
}

std::optional<SurfacePlace> below(const Level level, const SurfacePlace& from, const float radius, const float deepest)
{
    constexpr int halvings = 16;
    const float core = g_foothold->clear * radius;
    const Fvector begin = middle(from, radius);
    const auto after = [&begin](const float way) { return Fvector{begin.x, begin.y - way, begin.z}; };
    float falls = deepest;
    bool lands = false;
    for (const SurfaceTriangle& corners : level)
    {
        if (!BallSweep::touches(begin, after(falls), core, corners))
            continue;
        lands = true;
        float clear = 0.f;
        for (int i = 0; i < halvings; ++i)
        {
            const float half = (clear + falls) / 2.f;
            (BallSweep::touches(begin, after(half), core, corners) ? falls : clear) = half;
        }
    }
    if (!lands)
        return {};
    const Fvector rest = after(falls);
    if (const std::optional<SurfacePlace> place = nearest(level, rest, g_foothold->lands_within * radius, radius))
        return place;
    // On an edge.
    return SurfacePlace{{rest.x, rest.y - core, rest.z}, {0.f, 1.f, 0.f}};
}

bool bears(const Level level, const SurfacePlace& place, const float radius)
{
    const float reach = g_foothold->bears_within * radius;
    const Fvector ball = middle(place, radius);
    return std::any_of(level.begin(), level.end(), [&](const SurfaceTriangle& corners) {
        return BallSweep::distance_sqr(ball, corners) < _sqr(reach);
    });
}

bool lets_through(const Level level, const Leap& leap, const float radius)
{
    const float core = g_foothold->clear * radius;
    Fvector places[Pieces + 1];
    Fbox boxes[Pieces];
    for (int i = 0; i <= Pieces; ++i)
    {
        const float time = leap.duration() * float(i) / Pieces;
        places[i].mad(leap.at(time), leap.up(time), radius);
    }
    for (int i = 0; i < Pieces; ++i)
    {
        boxes[i].invalidate();
        boxes[i].modify(places[i]);
        boxes[i].modify(places[i + 1]);
        boxes[i].grow(core);
    }
    for (const SurfaceTriangle& corners : level)
    {
        Fbox around;
        around.invalidate();
        for (const Fvector& corner : corners)
            around.modify(corner);
        for (int i = 0; i < Pieces; ++i)
            if (around.intersect(boxes[i]) && BallSweep::touches(places[i], places[i + 1], core, corners))
                return false;
    }
    return true;
}

Fbox box_of(const Leap& leap, const float radius)
{
    Fbox box;
    box.invalidate();
    for (int i = 0; i <= Pieces; ++i)
        box.modify(leap.at(leap.duration() * float(i) / Pieces));
    return box.grow(2.f * radius);
}
} // namespace Nav::Foothold
