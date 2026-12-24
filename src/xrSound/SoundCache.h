// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "SoundJob.h"
#include "SoundLevels.h"

#include "xrCommon/xr_vector.h"
#include "xrCore/Platform/Thread.h"

#include <AL/al.h>

class CSoundRender_Source;

// A short sound decoded whole, one for every voice that plays it.
struct SoundSample
{
    enum State : u8
    {
        Absent,
        Decoding,
        Decoded, // and not given to OpenAL yet
        Ready,
        Failed,
    };
    std::atomic<u8> state{ Absent };
    SoundJob job;
    xr_vector<s16> samples; // until OpenAL has them
    float scale{ 1.f };     // the buffer holds it so many times quieter: a wave over the full scale is not cut
    xr_vector<SoundLevel> levels; // slice by slice
    float loudest{};              // the energy of its loudest tenth of a second
    ALuint buffer{};
    u32 bytes{};
    u32 voices{}; // that play it or wait for it
    u32 used{};   // the tick it was last asked for in
};

// The decoded short sounds, and the long ones that many voices play at once: what is played again and again is decoded
// once, and what has not been played for longest goes when there are more of them than the budget takes. A sound too
// long for it is streamed (SoundStream.h); what there is to find in its samples is found by a task of the cache's too.
// Of the mixer's thread alone; only the work on the samples is done by tasks.
class SoundCache final : Noncopyable
{
public:
    static constexpr float LONGEST = 3.f; // seconds
    static constexpr float LONGEST_SHARED = 120.f; // of what many voices play at once

    struct Counters
    {
        u32 hits{}, misses{}, evicted{}, sounds{};
        u64 bytes{};
    };

    // `decoded` is raised whenever a sound is.
    explicit SoundCache(Platform::Signal& decoded) : m_decoded(decoded) {}
    ~SoundCache() { clear(); }

    // Whether it is to play from here; `looped`, only what goes round without a step in its wave. What its rule has
    // `shared` is a steady noise, which hides that its wave is let go to nothing where it begins again.
    [[nodiscard]] static bool takes(const CSoundRender_Source& source, bool looped, bool shared);

    // For a voice that is to play it: the sample stays until the voice lets it go.
    void acquire(CSoundRender_Source& source);
    void release(CSoundRender_Source& source);
    // Of what has been acquired; once it is `Ready` everything of the sample is known.
    [[nodiscard]] SoundSample::State state(CSoundRender_Source& source);

    // Has the samples of a sound that is not acquired looked at. True once everything of them is known.
    bool examine(CSoundRender_Source& source);

    // Once a tick.
    void update(u64 budget);
    void clear();

    [[nodiscard]] Counters counters() const;

private:
    Platform::Signal& m_decoded;
    xr_vector<CSoundRender_Source*> m_listed;
    xr_vector<const SoundJob*> m_examinations;
    std::atomic<u64> m_bytes{};
    u32 m_tick{};
    u32 m_hits{}, m_misses{}, m_evicted{};

    void decode(CSoundRender_Source& source);
    void forget(CSoundRender_Source& source);
};
