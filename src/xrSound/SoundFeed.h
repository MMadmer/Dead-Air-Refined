// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "Common/Noncopyable.hpp"
#include "xrCommon/xr_vector.h"
#include "xrCore/Threading/Lock.hpp"
#include "xrCore/xr_types.h"

#include <array>
#include <atomic>

// The sound of a film that is decoded outside the sound engine. Whoever decodes it puts the samples in on a thread of his
// own, the mixer takes them out on its, and says how far the listener has come in them: the picture goes by that.
class SoundFeed final : Noncopyable
{
public:
    static constexpr u32 CHANNELS = 2; // that come out, however many go in

    // `speakers` tells where the channels belong (Platform::VideoSound); 0 is their usual order.
    SoundFeed(u32 rate, u32 channels, u32 speakers);

    [[nodiscard]] u32 rate() const { return m_rate; }

    // How many frames there is room for, a second of them at most, and those that are put into it: interleaved, or
    // silence without samples.
    [[nodiscard]] u32 room() const;
    void put(const float* samples, u32 frames);
    // From any thread: it fades out, and nobody puts anything in any more.
    void leave(float seconds) { m_leaving = seconds; }
    // From any thread: how much of it the listener has heard at the moment, in seconds.
    [[nodiscard]] double heard() const;

    // The mixer's.
    [[nodiscard]] u32 ahead() const; // frames that wait to be taken
    void take(float* samples, u32 frames);
    [[nodiscard]] float leaving() const { return m_leaving; }
    // Once a tick: how many seconds of what was taken are still to be heard, and whether they are being heard.
    void tell(double behind, bool goes);

private:
    static constexpr u32 SPEAKERS = 8; // more channels than that are not heard

    u32 m_rate, m_channels;
    std::array<std::array<float, CHANNELS>, SPEAKERS> m_shares{}; // of each channel in what comes out

    // A ring of frames; both counts go on for ever.
    u32 m_size;
    xr_vector<float> m_samples;
    std::atomic<u64> m_put{}, m_taken{};
    std::atomic<float> m_leaving{};

    // When it was told last, by the system's clock, and how far what is heard is ahead of that clock.
    mutable Lock m_lock;
    double m_told{}, m_lead{};
    bool m_goes{};
};
