// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/_vector3d_ext.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

// A ball that goes straight from a place to a place, and a triangle, both sides of which stop it. After C. Ericson,
// Real-Time Collision Detection, 5.1.
namespace BallSweep
{
using Triangle = std::array<Fvector, 3>;

// Of a place from a triangle, squared.
inline float distance_sqr(const Fvector& place, const Triangle& corners)
{
    const auto& [a, b, c] = corners;
    const Fvector ab = b - a, ac = c - a, from_a = place - a;
    const float a_ab = ab.dotproduct(from_a), a_ac = ac.dotproduct(from_a);
    if (a_ab <= 0.f && a_ac <= 0.f)
        return from_a.square_magnitude();

    const Fvector from_b = place - b;
    const float b_ab = ab.dotproduct(from_b), b_ac = ac.dotproduct(from_b);
    if (b_ab >= 0.f && b_ac <= b_ab)
        return from_b.square_magnitude();

    const float over_ab = a_ab * b_ac - b_ab * a_ac;
    if (over_ab <= 0.f && a_ab >= 0.f && b_ab <= 0.f)
        return (from_a - ab * (a_ab / (a_ab - b_ab))).square_magnitude();

    const Fvector from_c = place - c;
    const float c_ab = ab.dotproduct(from_c), c_ac = ac.dotproduct(from_c);
    if (c_ac >= 0.f && c_ab <= c_ac)
        return from_c.square_magnitude();

    const float over_ac = c_ab * a_ac - a_ab * c_ac;
    if (over_ac <= 0.f && a_ac >= 0.f && c_ac <= 0.f)
        return (from_a - ac * (a_ac / (a_ac - c_ac))).square_magnitude();

    const float over_bc = b_ab * c_ac - c_ab * b_ac;
    const float along_b = b_ac - b_ab, along_c = c_ab - c_ac;
    if (over_bc <= 0.f && along_b >= 0.f && along_c >= 0.f)
        return (from_b - (c - b) * (along_b / (along_b + along_c))).square_magnitude();

    const float whole = over_bc + over_ac + over_ab;
    return (from_a - ab * (over_ac / whole) - ac * (over_ab / whole)).square_magnitude();
}

// Of a segment from another, squared.
inline float distance_sqr(const Fvector& from, const Fvector& to, const Fvector& other_from, const Fvector& other_to)
{
    constexpr float point = 1e-10f; // shorter than this, squared, a segment is one
    const auto share = [](const float value) { return std::clamp(value, 0.f, 1.f); };
    const Fvector way = to - from, other_way = other_to - other_from, between = from - other_from;
    const float length = way.square_magnitude(), other_length = other_way.square_magnitude();
    const float other_ahead = other_way.dotproduct(between);

    float part = 0.f, other_part = 0.f;
    if (length <= point)
        other_part = other_length <= point ? 0.f : share(other_ahead / other_length);
    else
    {
        const float ahead = way.dotproduct(between);
        if (other_length <= point)
            part = share(-ahead / length);
        else
        {
            const float both = way.dotproduct(other_way);
            const float across = length * other_length - both * both;
            part = across > point ? share((both * other_ahead - ahead * other_length) / across) : 0.f;
            other_part = (both * part + other_ahead) / other_length;
            if (other_part < 0.f)
                part = share(-ahead / length);
            else if (other_part > 1.f)
                part = share((both - ahead) / length);
            other_part = share(other_part);
        }
    }
    return (between + way * part - other_way * other_part).square_magnitude();
}

// The share of a way at which it goes through the triangle, from either side. A hair is added to the triangle, so that
// nothing slips between two that share an edge.
inline std::optional<float> crossing(const Fvector& from, const Fvector& way, const Triangle& corners)
{
    constexpr float hair = 1e-4f;
    const Fvector ab = corners[1] - corners[0], ac = corners[2] - corners[0], start = from - corners[0];
    const Fvector way_ac = Fvector().crossproduct(way, ac);
    const float across = ab.dotproduct(way_ac);
    if (std::abs(across) < 1e-9f)
        return std::nullopt;
    const float b = start.dotproduct(way_ac) / across;
    if (b < -hair || b > 1.f + hair)
        return std::nullopt;
    const Fvector start_ab = Fvector().crossproduct(start, ab);
    const float c = way.dotproduct(start_ab) / across;
    if (c < -hair || b + c > 1.f + hair)
        return std::nullopt;
    const float share = ac.dotproduct(start_ab) / across;
    return share >= 0.f && share <= 1.f ? std::optional(share) : std::nullopt;
}

// Whether the ball touches the triangle on its way.
inline bool touches(const Fvector& from, const Fvector& to, const float radius, const Triangle& corners)
{
    const float limit = radius * radius;
    if (distance_sqr(from, corners) < limit || distance_sqr(to, corners) < limit)
        return true;
    for (size_t i = 0; i < corners.size(); ++i)
        if (distance_sqr(from, to, corners[i], corners[(i + 1) % corners.size()]) < limit)
            return true;
    return crossing(from, to - from, corners).has_value();
}
} // namespace BallSweep
