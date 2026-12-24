// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/_vector3d.h"
#include "xrCore/xr_types.h"

#include <algorithm>

// How near the camera comes to a piece of the level while the piece is read: the way it goes, for as long as pieces have
// lately taken to come. The times are milliseconds of a clock that the game's own time does not bend.
class PieceApproach
{
public:
    void look(const Fvector& camera, u32 now)
    {
        const float seconds = float(now - m_looked) * 1e-3f;
        if (m_known && seconds > 0.f)
        {
            const Fvector speed = Fvector().sub(camera, m_camera).mul(1.f / seconds);
            // A camera set down somewhere else goes nowhere yet.
            if (speed.square_magnitude() > FASTEST * FASTEST)
                m_speed = {0.f, 0.f, 0.f};
            else
                m_speed.lerp(m_speed, speed, std::min(seconds / STEADY, 1.f));
        }
        m_known = true;
        m_camera = camera;
        m_looked = now;
    }

    // A piece that was read beside the game stands in the level.
    void came(u32 asked, u32 now)
    {
        const float seconds = std::clamp(float(now - asked) * 1e-3f, SHORTEST, LONGEST);
        m_reading += (seconds - m_reading) * SHARE;
    }

    float nearest(const Fvector& place) const
    {
        const Fvector way = Fvector().mul(m_speed, m_reading);
        const Fvector aside = Fvector().sub(place, m_camera);
        const float square = way.square_magnitude();
        const float at = square > 0.f ? std::clamp(aside.dotproduct(way) / square, 0.f, 1.f) : 0.f;
        return Fvector().mad(aside, way, -at).magnitude();
    }

private:
    static constexpr float FASTEST = 100.f; // metres a second
    static constexpr float STEADY = 0.5f; // seconds a turn takes to count in full
    static constexpr float SHORTEST = 0.25f, LONGEST = 5.f; // seconds
    static constexpr float SHARE = 0.25f; // of the latest piece in what they take

    Fvector m_camera{};
    Fvector m_speed{};
    float m_reading{1.f};
    u32 m_looked{};
    bool m_known{};
};
