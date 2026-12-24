// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/_vector3d_ext.h"

#include <cfloat>
#include <span>

// A box that goes along a line among convex bodies: when it meets one, from which side, and how to get out of one it is in.
// By separating axes, so a meeting is found exactly however thin the body and however long the way.
namespace BoxSweep
{
struct Box
{
    Fvector centre;
    Fvector axis[3]; // square to each other, of length one
    Fvector half;

    float reach(const Fvector& along) const
    {
        return std::abs(axis[0].dotproduct(along)) * half.x + std::abs(axis[1].dotproduct(along)) * half.y +
            std::abs(axis[2].dotproduct(along)) * half.z;
    }
};

// What a body is to the test: its corners, the directions its faces look in and its edges run in, and how thick it is
// around all that. Around a corner of the box a thick body counts as a little thicker than it is.
struct Body
{
    std::span<const Fvector> points;
    std::span<const Fvector> faces;
    std::span<const Fvector> edges;
    float radius{};
};

struct Touch
{
    float time{ 1.f }; // the share of the way that is free
    Fvector normal{ 0.f, 0.f, 0.f }; // from the body to the box
};

namespace detail
{
// Where the box and the body stand to each other along one direction.
struct Span
{
    float ahead, behind; // the way along the direction until they part, the box going forward and back; both positive: they overlap
};

inline Span span_along(const Box& box, const Body& body, const Fvector& along)
{
    float low = FLT_MAX, high = -FLT_MAX;
    for (const Fvector& point : body.points)
    {
        const float place = point.dotproduct(along);
        low = std::min(low, place);
        high = std::max(high, place);
    }
    const float middle = box.centre.dotproduct(along);
    const float reach = box.reach(along) + body.radius;
    return { high + reach - middle, middle + reach - low };
}

// Calls `see` with every direction two bodies may be parted along, until it says no.
template <typename See>
bool every_axis(const Box& box, const Body& body, See&& see)
{
    for (const Fvector& face : body.faces)
    {
        if (!see(face))
            return false;
    }
    for (const Fvector& face : box.axis)
    {
        if (!see(face))
            return false;
    }
    for (const Fvector& edge : body.edges)
    {
        for (const Fvector& own : box.axis)
        {
            Fvector across;
            across.crossproduct(edge, own);
            const float length = across.magnitude();
            if (length > 1e-3f && !see(across / length))
                return false;
        }
    }
    if (body.radius > 0.f)
    {
        Fvector middle{ 0.f, 0.f, 0.f };
        for (const Fvector& point : body.points)
            middle.add(point);
        const Fvector between = box.centre - middle / float(body.points.size());
        const float length = between.magnitude();
        if (length > 1e-3f && !see(between / length))
            return false;
    }
    return true;
}
} // namespace detail

// The shortest way out of a body the box overlaps; false: it does not.
inline bool way_out(const Box& box, const Body& body, Fvector& out)
{
    float least = FLT_MAX;
    return detail::every_axis(box, body, [&](const Fvector& along) {
        const detail::Span span = detail::span_along(box, body, along);
        if (span.ahead <= 0.f || span.behind <= 0.f)
            return false;
        if (const float depth = std::min(span.ahead, span.behind); depth < least)
        {
            least = depth;
            out = along * (span.ahead < span.behind ? depth : -depth);
        }
        return true;
    });
}

// The box goes by `way`. True: it meets the body before `first` says something else is met, and `first` tells of this one.
// A body the box is in already stops it only from going deeper.
inline bool meets(const Box& box, const Fvector& way, const Body& body, Touch& first)
{
    float enter = -FLT_MAX, leave = FLT_MAX;
    Fvector normal{ 0.f, 0.f, 0.f };
    const bool may_meet = detail::every_axis(box, body, [&](const Fvector& along) {
        const detail::Span span = detail::span_along(box, body, along);
        const float speed = way.dotproduct(along);
        if (std::abs(speed) < 1e-7f)
            return span.ahead > 0.f && span.behind > 0.f;

        // They overlap along this direction from when the box has come to the near side until it is past the far one.
        const float from = (speed > 0.f ? -span.behind : span.ahead) / speed;
        const float to = (speed > 0.f ? span.ahead : -span.behind) / speed;
        if (from > enter)
        {
            enter = from;
            normal = along * (speed > 0.f ? -1.f : 1.f);
        }
        leave = std::min(leave, to);
        return enter < leave && leave > 0.f && enter < first.time;
    });
    if (!may_meet || enter == -FLT_MAX)
        return false;

    if (enter < 0.f)
    {
        Fvector out;
        if (!way_out(box, body, out))
            return false;
        const float depth = out.magnitude();
        if (depth > 0.f)
            normal = out / depth;
        if (way.dotproduct(normal) >= 0.f)
            return false;
        enter = 0.f;
    }
    first = { enter, normal };
    return true;
}
} // namespace BoxSweep
