// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// When the feet of a playing clip come down. It goes by the clip's own time, whatever its rate, and from one clip to the next
// it goes on: no foot is heard twice for one step, and none is left out.
#pragma once

#include "xrCore/xrCore.h"

#include <array>
#include <optional>
#include <span>
#include <utility>

class StepClock
{
public:
    static constexpr u32 most_legs = 4;

    struct Moment
    {
        float seconds{}; // of the clip
        float power{};
        u32 leg{};
    };

private:
    struct Due
    {
        float power{};
        u32 since{};
    };

    xr_vector<Moment> m_moments;
    float m_turn{}; // seconds of the clip after which it repeats: zero of one that does not
    float m_cycle{}; // seconds of the clip between two steps of a foot
    float m_told{}; // as far as it is told
    u32 m_passed_at{};
    std::array<std::optional<u32>, most_legs> m_down_at{};
    std::array<std::optional<Due>, most_legs> m_due{};

public:
    // Nothing plays.
    void clear();
    // Another clip plays from this moment of it on, `rate` seconds of it in a second. Of the one before it is told first.
    void begin(std::span<const Moment> moments, float turn, float cycle, float at, float rate, u32 time);
    // The clip has come to this moment.
    void pass(float at, float rate, u32 time);

    // The feet that have come down since it was asked last, each with its power.
    template <typename Down>
    void tell(const u32 time, const Down& down)
    {
        for (u32 leg = 0; leg < most_legs; ++leg)
        {
            const std::optional<Due> due = std::exchange(m_due[leg], std::nullopt);
            if (!due || time - due->since > too_late)
                continue;
            m_down_at[leg] = time;
            down(leg, due->power);
        }
    }

private:
    static constexpr u32 too_late = 200; // milliseconds

    // Cycles of this clip since the foot came down: none if it never did.
    std::optional<float> cycles_since(u32 leg, float rate, u32 time) const;
    void make_due(const Moment& moment, float rate, u32 time);
};
