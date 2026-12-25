// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "place/seats/ExitSearch.h"

namespace
{
constexpr float exit_beside = 0.15f; // between the object and the body next to it
constexpr float exit_further = 0.8f; // the second way round is made this much further off
constexpr int exit_directions = 12;
} // namespace

bool ExitSearch::find(const ExitRoom& room, Fvector& feet) const
{
    const auto suits = [&](const Fvector& point) {
        Fvector stands;
        if (!room.stands(point, stands) || !room.passes(from, Fvector(stands).add(Fvector{0.f, middle, 0.f})))
            return false;
        feet = stands;
        return true;
    };

    if (std::ranges::any_of(named, suits))
        return true;

    Fvector centre, half;
    bounds.get_CD(centre, half);
    object.transform_tiny(centre);
    const auto reach = [&](const Fvector& along) {
        return _abs(object.i.dotproduct(along)) * half.x + _abs(object.j.dotproduct(along)) * half.y +
            _abs(object.k.dotproduct(along)) * half.z;
    };
    const float height = reach({0.f, 1.f, 0.f});

    // His side of the object; who sits in the middle of it gets out to the right.
    Fvector side = Fvector(from).sub(centre);
    side.y = 0.f;
    if (side.magnitude() < 0.1f)
        side.set(object.i.x, 0.f, object.i.z);
    const float his = side.magnitude() < EPS_L ? 0.f : side.getH();

    for (const float off : {exit_beside, exit_beside + exit_further})
    {
        for (int i = 0; i < exit_directions; ++i)
        {
            // One step to the one hand, one to the other, and so on to the far side.
            const int step = i % 2 ? (i + 1) / 2 : -(i / 2);
            const Fvector away = Fvector().setHP(his + float(step) * PI_MUL_2 / float(exit_directions), 0.f);
            Fvector point = Fvector(centre).mad(away, reach(away) + radius + off);
            point.y = from.y - middle;
            if (suits(point))
                return true;
        }
    }
    return suits(Fvector(centre).add(Fvector{0.f, height, 0.f}));
}
