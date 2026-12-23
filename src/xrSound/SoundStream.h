// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "SoundFile.h"
#include "SoundJob.h"

#include "xrCore/Threading/Lock.hpp"

#include <AL/al.h>

#include <array>

class CSoundRender_Source;

// What one emitter plays: the sound and the tails attached to it, one after another. Every place in it is in seconds
// of the sound itself, whatever speed it plays at.
struct SoundChain
{
    static constexpr u32 MAX_PARTS = 3;

    std::array<CSoundRender_Source*, MAX_PARTS> parts{};
    u32 count{};

    void add(CSoundRender_Source* source);
    [[nodiscard]] double length() const;
};

// Plays a chain through an OpenAL source from a queue of blocks that a task keeps full. The tenth of a second at the
// front is heard as soon as it is decoded, the whole second behind it covers any hitch of the game.
class SoundStream final : Noncopyable
{
public:
    static constexpr u32 BLOCKS = 10;
    static constexpr float BLOCK = .1f; // seconds

    void create(ALuint source);
    void destroy();

    void start(const SoundChain& chain, double from, bool looped);
    void stop();
    // Once a frame.
    void update();

    // While no voice plays: lets go of the file once the task has seen that it is to stop.
    void tidy();
    // Until the task has.
    void settle();

    // It cannot play anything else before the task has seen that it is to stop.
    [[nodiscard]] bool busy() const { return m_job.busy(); }

    // The queue ran dry, and the sound goes on from where it stood still: that place, once.
    [[nodiscard]] bool take_resumed(double& at);

private:
    ALuint m_source{};
    std::array<ALuint, BLOCKS> m_buffers{};

    // Of the task while it runs.
    SoundChain m_chain;
    bool m_looped{};
    bool m_ended{};
    u32 m_rate{}, m_channels{};
    u32 m_part{};     // of the chain
    double m_frame{}; // of the part, at its own rate
    std::array<ALuint, BLOCKS> m_free{};
    u32 m_free_count{};
    SoundFile m_file;
    u32 m_file_part{};
    xr_vector<float> m_block, m_decoded;

    // Between the task that queues and plays and the frame that stops.
    Lock m_lock;
    std::atomic_bool m_cancelled{};
    std::atomic<double> m_resumed{ -1. };

    SoundJob m_job;

    [[nodiscard]] double place() const;
    void seek(double to);
    void fill();
    void queue(ALuint buffer, double from);
    void unqueue(ALint count);
    u32 decode_block();
    u32 decode_part(float* to, u32 frames);
};
