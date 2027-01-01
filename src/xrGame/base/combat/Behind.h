// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a line goes through behind a face of the level it has entered by. A level is made of closed solids, of faces nothing
// closes - a fence, a roof, the ground - and of both standing in one another. The first thing behind the entry decides
// which of them it was, so the search ends there and every other thing is met by its own face.
#pragma once

#include "xrCDB/xrCDB.h"
#include "xrCore/Tuning.h"

#include <algorithm>

namespace combat
{
// configs\engine\bullet_flight.ltx.
struct FaceRules
{
    // Metres. Faces closer to one another along the line than this stand in one place: the two sides of a sheet, two walls
    // side by side.
    float one_place;
    // A front this near behind another belongs to the same thing: a beam in a wall, boards that overlap. A farther one
    // stands behind a sheet, and there is air between them.
    float overlap_reach;

    void Read(const Tuning::Section& in)
    {
        in(one_place, "one_place", EPS_L);
        in(overlap_reach, "overlap_reach");
    }
};
inline const Tuning::Table<FaceRules> g_faces{"engine_bullet_faces"};

struct Behind
{
    enum class Kind : u8
    {
        sheet, // air
        solid, // a solid, which ends at the face
        overlap, // a solid, in which another begins at the face
        barrier, // a solid, and at the face begins what the line does not get into
    };

    Kind kind{Kind::sheet};
    float distance{}; // from the entry to the face, in metres
    int triangle{-1};
};

// The line has entered at `point` by the front of `triangle` along `direction`, a unit vector, and goes on for `reach`.
// `lets_in(triangle)` says whether it gets in by a front.
template <typename LetsIn>
Behind look_behind(CDB::COLLIDER& collider, const CDB::MODEL& level, const Fvector& point, const Fvector& direction,
    const int triangle, const float reach, LetsIn&& lets_in)
{
    struct Place
    {
        int back{-1};
        int front{-1};
        bool hard{};
    };
    const auto cast = [&](const u32 mode, const float from, const float to) {
        collider.ray_query(mode, &level, Fvector().mad(point, direction, from), direction, to - from);
        return collider.r_count();
    };
    // Takes the faces the last cast has found.
    const auto note = [&](Place& place) {
        for (size_t i = 0; i < collider.r_count(); ++i)
        {
            const CDB::RESULT& face = collider.r_begin()[i];
            if (face.id == triangle)
                continue;
            if (Fvector().mknormal(face.verts[0], face.verts[1], face.verts[2]).dotproduct(direction) >= 0.f)
                place.back = face.id;
            else if (!place.hard)
            {
                place.front = face.id;
                place.hard = !lets_in(face.id);
            }
        }
    };

    constexpr u32 every_face = 0;
    const float one_place = g_faces->one_place, overlap_reach = g_faces->overlap_reach;
    // One of the two sides of a sheet may answer a hair before the other.
    const float hair = one_place * .5f;
    Place entry;
    cast(every_face, -hair, one_place);
    note(entry);
    if (entry.hard)
        return {Behind::Kind::barrier, 0.f, entry.front};
    if (entry.back >= 0)
        return {};

    Behind passed; // the end of the last solid the line has gone through
    float from = one_place, begin = 0.f;
    while (from < reach && cast(CDB::OPT_ONLYNEAREST, from, reach))
    {
        const float at = from + collider.r_begin()->range;
        Place place;
        note(place);
        cast(every_face, std::max(from, at - hair), at + one_place);
        note(place);

        if (place.front < 0 && place.back < 0)
        {
            // The entry itself, met again under a line that grazes it.
            from = at + one_place;
            continue;
        }
        if (place.front < 0)
            return {Behind::Kind::solid, at, place.back};
        if (at - begin > overlap_reach)
            break;
        if (place.hard)
            return {Behind::Kind::barrier, at, place.front};
        if (place.back < 0)
            return {Behind::Kind::overlap, at, place.front};
        // Two solids side by side: the next one begins where this one ends.
        passed = {Behind::Kind::solid, at, place.back};
        begin = at;
        from = at + one_place;
    }
    return passed;
}
} // namespace combat
