// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "place/seats/ExitSearch.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\seats.ltx
struct WaysOut
{
    float beside, further;
    int directions;
    float in_middle;

    void Read(const Tuning::Section& in)
    {
        in(beside, "beside");
        in(further, "further");
        in(directions, "directions", 1);
        in(in_middle, "in_middle");
    }
};
const Tuning::Table<WaysOut> g_ways_out{"engine_seats_exit"};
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
    if (side.magnitude() < g_ways_out->in_middle)
        side.set(object.i.x, 0.f, object.i.z);
    const float his = side.magnitude() < EPS_L ? 0.f : side.getH();

    const int directions = g_ways_out->directions;
    for (const float off : {g_ways_out->beside, g_ways_out->beside + g_ways_out->further})
    {
        for (int i = 0; i < directions; ++i)
        {
            // One step to the one hand, one to the other, and so on to the far side.
            const int step = i % 2 ? (i + 1) / 2 : -(i / 2);
            const Fvector away = Fvector().setHP(his + float(step) * PI_MUL_2 / float(directions), 0.f);
            Fvector point = Fvector(centre).mad(away, reach(away) + radius + off);
            point.y = from.y - middle;
            if (suits(point))
                return true;
        }
    }
    return suits(Fvector(centre).add(Fvector{0.f, height, 0.f}));
}
