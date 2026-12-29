// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "player/LedgeSearch.h"
#include "Common/world/BodyFrame.h"

namespace
{
constexpr float ledge_flat = 0.8660254f; // the cosine of 30 degrees
// A ray that goes straight down passes along a wall; this one comes to meet it.
constexpr float ledge_ray_tilt = 0.01f;

constexpr float ledge_width = 0.08f;
constexpr float ledge_width_step = 0.1f;
// He gets on a little behind the edge where there is room for it.
constexpr float ledge_further_in[]{0.05f, 0.025f};

constexpr float ledge_pass_height = 0.15f;
constexpr float ledge_off_the_floor = 0.02f;
} // namespace

bool LedgeSearch::Find(const BodyFrame& feet, const Fvector& eye, const Fvector& look, const LedgeFaces& faces)
{
    miss = "no point";
    const Fvector& up = feet.up;
    const auto height_of = [&feet](const Fvector& point) { return feet.height(Fvector().sub(point, feet.position)); };
    const Fvector way = feet.flat(look);
    const float level = way.magnitude();
    if (level < EPS_L || !steps)
        return false;

    const float eye_height = height_of(eye);
    float from_height = highest;
    if (by_gaze)
    {
        const float rise = feet.height(look);
        from_height = clampr(rise < 0.f ? headroom : eye_height + depth * rise / level, lowest, highest);
    }
    const float range = from_height - lowest;
    if (range < EPS_L)
        return false;

    const Fvector ground = Fvector().mad(eye, up, -eye_height);
    const Fvector down = Fvector().mad(Fvector().invert(up), way, ledge_ray_tilt / level).normalize();
    const auto look_down = [&](const Fvector& over, LedgeFace& face, Fvector& point)
    {
        const Fvector from = Fvector().mad(over, up, from_height - height_of(over));
        const bool met = faces.Meet(from, down, range, face);
        point.mad(from, down, met ? face.range : range);
        return met;
    };
    const auto flat = [&up](const LedgeFace& face) { return face.normal.dotproduct(up) > ledge_flat; };
    const auto goes_on = [&](const Fvector& point)
    {
        LedgeFace face;
        Fvector behind;
        return !look_down(Fvector().mad(point, way, ledge_width), face, behind) ||
            _abs(height_of(behind) - height_of(point)) < ledge_width_step;
    };
    const auto carries = [&](const LedgeFace& face, const Fvector& point)
    {
        LedgeFace ceiling;
        return face.holds && !faces.Meet(point, up, low_room > 0.f ? _min(low_room, headroom) : headroom, ceiling);
    };
    const auto is_free = [&faces](const Fvector& from, const Fvector& to)
    {
        Fvector dir = Fvector().sub(to, from);
        const float length = dir.magnitude();
        LedgeFace face;
        return length < EPS_L || !faces.Meet(from, dir.div(length), length, face);
    };

    LedgeFace face;
    Fvector point;
    float along = 0.f;
    wall.mad(ground, up, from_height).mad(down, range);
    u32 step = 1;
    for (; step <= steps; ++step)
    {
        along = depth * float(step) / float(steps);
        if (!look_down(Fvector().mad(ground, way, along), face, point))
            wall = point;
        else if (flat(face) && (!wide || goes_on(point)))
            break;
    }
    if (step > steps)
        return false;
    if (!carries(face, point))
    {
        miss = "no room";
        return false;
    }

    top = point;
    normal = face.normal;
    for (const float further : ledge_further_in)
    {
        if (look_down(Fvector().mad(ground, way, along + further), face, point) && flat(face) && carries(face, point))
        {
            top = point;
            normal = face.normal;
            break;
        }
    }

    height = height_of(top);
    room = faces.Meet(top, up, headroom, face) ? face.range : headroom;
    pass.mad(wall, up, height + ledge_pass_height - height_of(wall));
    if (!is_free(Fvector().mad(ground, up, ledge_off_the_floor), pass) ||
        !is_free(pass, Fvector().mad(top, up, ledge_pass_height)))
    {
        miss = "path blocked";
        return false;
    }
    miss = "";
    return true;
}
