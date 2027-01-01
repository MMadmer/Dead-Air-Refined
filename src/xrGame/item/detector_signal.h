// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// When a detector sounds for a thing in its reach, and how high.
#pragma once

#include "xrCore/Tuning.h"

namespace detector
{
// The signals for one thing in reach.
struct SignalClock
{
    float period{}; // s
    float since{};

    // Whether the next signal is given now; `seconds` have passed since the last question.
    bool due(const float seconds)
    {
        since += seconds;
        if (since < period)
            return false;
        since = period > 0.f ? std::fmod(since, period) : 0.f;
        return true;
    }
};

struct Tone
{
    float period; // s
    float pitch;
};

struct SignalPitch
{
    float pitch_at_it, pitch_lost;

    void Read(const Tuning::Section& in)
    {
        in(pitch_at_it, "pitch_at_it");
        in(pitch_lost, "pitch_lost");
    }
};
inline const Tuning::Table<SignalPitch> g_signal_pitch{"engine_detector_signal"};

// The nearer the thing, the more often the detector sounds and the higher. `shortest` and `longest` are the periods at the
// thing and at the end of the reach; `share` is how far it is, 0..1 of the reach.
inline Tone tone_at(const float shortest, const float longest, const float share)
{
    return {shortest + (longest - shortest) * share * share, g_signal_pitch->pitch_at_it - g_signal_pitch->pitch_lost * share};
}
} // namespace detector
