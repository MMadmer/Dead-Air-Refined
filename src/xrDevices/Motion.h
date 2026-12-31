// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/_vector2.h"
#include "xrCore/xr_types.h"

#include <utility>

// What a gamepad's motion comes to over the time it took, whenever the game asks: by the time each part of it happened at, not
// by frames.
namespace xray::devices
{
// A stick that is held: where it stood on average, and for how long.
class StickPath
{
    Fvector2 m_at{};
    Fvector2 m_way{}; // the places it stood in, each by its seconds
    float m_seconds{};
    u64 m_told{}; // up to here

    void go_on(const u64 time)
    {
        if (m_told && time > m_told)
        {
            const float seconds = float(double(time - m_told) * 1e-9);
            m_way.mad(m_at, seconds);
            m_seconds += seconds;
        }
        m_told = time;
    }

public:
    struct Held
    {
        Fvector2 at;
        float seconds;
    };

    StickPath() = default;
    explicit StickPath(const Fvector2& at) : m_at(at) {}

    [[nodiscard]] const Fvector2& at() const { return m_at; }

    void move(const Fvector2& to, const u64 time)
    {
        go_on(time);
        m_at = to;
    }

    // Since the last time, up to this one.
    [[nodiscard]] Held take(const u64 time)
    {
        go_on(time);
        const float seconds = std::exchange(m_seconds, 0.f);
        const Fvector2 way = std::exchange(m_way, {});
        return { seconds > 0.f ? Fvector2{ way.x / seconds, way.y / seconds } : m_at, seconds };
    }

    // It was nobody's until now.
    void forget(const u64 time) { (void)take(time); }
};

// A gyroscope tells how fast it is turned, in radians a second: the turn is that speed over the time since it last told.
class GyroPath
{
    u64 m_told{};

public:
    // To the right and down. `pitch` and `yaw`: around the axes that point to the right and up out of the gamepad.
    [[nodiscard]] Fvector2 turn(const u64 time, const float pitch, const float yaw)
    {
        // Hands that hold still are never quite still, and after a gap nobody knows how it was turned meanwhile.
        constexpr float TREMOR = 0.01f;
        constexpr double LONGEST_GAP = 0.05;

        const u64 before = std::exchange(m_told, time);
        const double seconds = before && time > before ? double(time - before) * 1e-9 : 0.;
        const Fvector2 speed{ -yaw, -pitch };
        if (seconds >= LONGEST_GAP || speed.magnitude() <= TREMOR)
            return {};
        return { speed.x * float(seconds), speed.y * float(seconds) };
    }
};
} // namespace xray::devices
