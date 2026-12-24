// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The body of who climbs: held by a surface, or in the air from one surface to another.
#pragma once

#include "Leap.h"

#include <optional>

namespace Nav
{
class ClimbBody
{
    SurfacePlace m_now{{}, {0.f, 1.f, 0.f}};
    Fvector m_velocity{};
    float m_turned{};
    std::optional<Leap> m_leap;
    float m_time{}; // since it leapt

public:
    // Somebody else puts it there.
    void put(const SurfacePlace& place);

    const SurfacePlace& now() const { return m_now; }
    // Where a surface bears it next: where it lands, or where it is.
    const SurfacePlace& lands() const { return m_leap ? m_leap->to() : m_now; }
    const Fvector& velocity() const { return m_velocity; }
    bool in_air() const { return m_leap.has_value(); }
    // How far its level has turned under it in the last frame, as a heading grows (BodyLevel.h).
    float turned() const { return m_turned; }

    // A frame in which the surface bears it to a place.
    void go(const SurfacePlace& to, float dt);
    // It is in the air from here on, until it lands.
    void leap(const Leap& leap);
    void fly(float dt);
    // Nothing happens to it in this frame.
    void rest();
};
} // namespace Nav
