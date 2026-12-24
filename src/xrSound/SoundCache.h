// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "SoundJob.h"

#include "xrCommon/xr_vector.h"

#include <AL/al.h>

class CSoundRender_Source;

// A short sound decoded whole, one for every voice that plays it.
struct SoundSample
{
    enum State : u8
    {
        Absent,
        Decoding,
        Ready,
        Failed,
    };
    std::atomic<u8> state{ Absent };
    SoundJob job;
    ALuint buffer{};
    u32 bytes{};
    u32 voices{}; // that play it or wait for it
    u32 used{};   // the update it was last asked for in
};

// The decoded short sounds: what is played again and again is decoded once, and what has not been played for longest
// goes when there are more of them than the budget takes. A sound too long for it is streamed (SoundStream.h).
// Whoever calls holds the lock of the voices.
class SoundCache final : Noncopyable
{
public:
    static constexpr float LONGEST = 3.f; // seconds

    struct Counters
    {
        u32 hits{}, misses{}, evicted{}, sounds{};
        u64 bytes{};
    };

    ~SoundCache() { clear(); }

    [[nodiscard]] static bool takes(const CSoundRender_Source& source);

    // For a voice that is to play it: the sample stays until the voice lets it go.
    void acquire(CSoundRender_Source& source);
    void release(CSoundRender_Source& source);

    // Once an update.
    void update(u64 budget);
    void clear();

    [[nodiscard]] Counters counters() const;

private:
    xr_vector<CSoundRender_Source*> m_listed;
    std::atomic<u64> m_bytes{};
    u32 m_update{};
    u32 m_hits{}, m_misses{}, m_evicted{};

    void decode(CSoundRender_Source& source);
    void forget(CSoundRender_Source& source);
};
