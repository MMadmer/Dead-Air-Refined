// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A key is down or up, and a wheel is turned and a pedal pressed over a time: the controls of a seat on their way to where
// whoever sits in it wants them.
#pragma once

#include "Common/world/ControlIntent.h"

#include <algorithm>

// Shares of the whole way a second; with none a control is at once where it is wanted.
struct ControlPace
{
    float wheel{};
    float pedal{};
};

class PacedControls
{
    float m_steer{}, m_throttle{}, m_brake{};

    static float towards(const float from, const float to, const float pace, const float seconds)
    {
        const float step = pace * seconds;
        return pace > 0.f ? from + std::clamp(to - from, -step, step) : to;
    }
    // A foot goes down on a pedal by degrees and comes off it at once.
    static float pressed(const float from, const float to, const float pace, const float seconds)
    {
        return to > from ? towards(from, to, pace, seconds) : to;
    }

public:
    // The intent becomes what the object is told now, so long after the last time.
    void follow(ControlIntent& intent, const ControlPace& pace, const float seconds)
    {
        intent.steer = m_steer = towards(m_steer, intent.steer, pace.wheel, seconds);
        intent.throttle = m_throttle = pressed(m_throttle, intent.throttle, pace.pedal, seconds);
        intent.brake = m_brake = pressed(m_brake, intent.brake, pace.pedal, seconds);
    }
};
