// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A leap of a body from a surface to a surface, as from a wall to the one across or from a ceiling to the ground: it is
// thrown, and its "up" turns evenly from the one it had to the one it will have.
#pragma once

#include "Path.h"

#include <optional>

namespace Nav
{
class Leap
{
    SurfacePlace m_from;
    SurfacePlace m_to;
    float m_gravity;
    float m_duration;
    Fvector m_velocity; // at first

public:
    Leap(const SurfacePlace& from, const SurfacePlace& to, float gravity, float duration);

    // That with the least of a throw which goes away from the one surface and comes down on the other. Nothing when no throw
    // does, as from the ground to a place behind a ceiling.
    static std::optional<Leap> least(const SurfacePlace& from, const SurfacePlace& to, float gravity);
    // It lets go and falls onto what is under it.
    static Leap fall(const SurfacePlace& from, const SurfacePlace& to, float gravity);

    const SurfacePlace& from() const { return m_from; }
    const SurfacePlace& to() const { return m_to; }
    float duration() const { return m_duration; }
    // The same leap so many times as fast.
    Leap hastened(float times) const { return {m_from, m_to, m_gravity, m_duration / times}; }

    // By the time since it has begun; past the end it falls on.
    Fvector at(float time) const;
    Fvector velocity(float time) const;
    Fvector up(float time) const;
};
} // namespace Nav
