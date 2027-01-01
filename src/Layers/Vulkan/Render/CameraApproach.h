// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/_vector3d.h"
#include "xrCore/Tuning.h"
#include "xrCore/xr_types.h"

#include <algorithm>
#include <cmath>

namespace xray::render
{
struct LoadingAhead
{
    float fastest, steady, latest_share, still;

    void Read(const Tuning::Section& in)
    {
        in(fastest, "fastest");
        in(steady, "steady", 0.001f);
        in(latest_share, "latest_share", 0.f, 1.f);
        in(still, "still", 0.001f);
    }
};
inline const Tuning::Table<LoadingAhead> g_loading_ahead{"engine_loading_ahead"};

// How near the camera comes to a place while something is loaded for it: the way it goes, for as long as such things have
// lately taken to come. The times are milliseconds of a clock that the game's own time does not bend.
class CameraApproach
{
public:
    // In seconds: what a load is taken to last at the least, at the most, and before the first one has come.
    CameraApproach(float shortest, float longest, float first) : m_shortest(shortest), m_longest(longest), m_loading(first) {}

    void look(const Fvector& camera, u32 now)
    {
        const float seconds = float(now - m_looked) * 1e-3f;
        // (Two frames of one millisecond are one look.)
        if (m_known && seconds <= 0.f)
            return;
        if (m_known)
        {
            const Fvector speed = Fvector().sub(camera, m_camera).mul(1.f / seconds);
            // A camera set down somewhere else goes nowhere yet.
            if (speed.square_magnitude() > g_loading_ahead->fastest * g_loading_ahead->fastest)
                m_speed = {0.f, 0.f, 0.f};
            else
                m_speed.lerp(m_speed, speed, std::min(seconds / g_loading_ahead->steady, 1.f));
        }
        m_known = true;
        m_camera = camera;
        m_looked = now;
        see_ahead();
    }

    // What was asked for then has come.
    void came(u32 asked, u32 now)
    {
        const float seconds = std::clamp(float(now - asked) * 1e-3f, m_shortest, m_longest);
        m_loading += (seconds - m_loading) * g_loading_ahead->latest_share;
        see_ahead();
    }

    // Whether the way ahead is long enough to change a distance.
    bool moves() const { return m_per_square > 0.f; }

    float nearest_square(const Fvector& place) const
    {
        const Fvector aside = Fvector().sub(place, m_camera);
        const float at = std::clamp(aside.dotproduct(m_way) * m_per_square, 0.f, 1.f);
        return Fvector().mad(aside, m_way, -at).square_magnitude();
    }
    float nearest(const Fvector& place) const { return std::sqrt(nearest_square(place)); }

private:
    void see_ahead()
    {
        m_way.mul(m_speed, m_loading);
        const float square = m_way.square_magnitude();
        m_per_square = square > g_loading_ahead->still * g_loading_ahead->still ? 1.f / square : 0.f;
    }

    float m_shortest, m_longest;
    float m_loading;
    Fvector m_camera{};
    Fvector m_speed{};
    Fvector m_way{}; // to where the camera is once what is asked for now has come
    float m_per_square{}; // one over the square of its length, zero for one who stands
    u32 m_looked{};
    bool m_known{};
};
} // namespace xray::render
