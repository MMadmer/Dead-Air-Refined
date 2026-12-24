// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "SoundFile.h"
#include "SoundLevels.h"
#include "SoundRender_Source.h"

#include <AL/al.h>

#include <array>

// Plays a chain through an OpenAL source from a queue of blocks the mixer's thread decodes ahead. The tenth of a second
// at the front is heard as soon as it is decoded, what is behind it covers a disk that is busy with something else.
class SoundStream final : Noncopyable
{
public:
    static constexpr u32 BLOCKS = 15;
    static constexpr float BLOCK = .1f; // seconds

    void open(ALuint source, const SoundChain& chain, double from, bool looped);
    // The source is stopped by then and holds no buffer.
    void close();

    // Once a tick: what has been heard makes room.
    void update();
    // One block more, after which a source that ran dry goes on. False when there is no room or nothing more to come.
    bool feed();

    // The blocks that are decoded and not heard yet.
    [[nodiscard]] u32 ahead() const { return m_queued; }
    [[nodiscard]] bool wants() const { return !m_over && m_queued < BLOCKS; }
    // The last block of the sound is decoded.
    [[nodiscard]] bool over() const { return m_over; }
    // Seconds in the queue, the block that is heard at the moment whole.
    [[nodiscard]] double queued_seconds() const;
    // The loudest of the next so many seconds of the sound.
    [[nodiscard]] SoundLevel next_level(float seconds) const;
    // The energy of the loudest block in the queue.
    [[nodiscard]] float loudest() const;

private:
    static constexpr u32 SLICES = 5; // of a block, for its levels

    ALuint m_source{};
    // A ring: the queue of the source is `m_queued` of them from `m_first` on.
    std::array<ALuint, BLOCKS> m_buffers{};
    std::array<u32, BLOCKS> m_frames{};
    std::array<std::array<SoundLevel, SLICES>, BLOCKS> m_levels{};
    u32 m_first{}, m_queued{};

    SoundChain m_chain;
    bool m_looped{};
    bool m_over{};
    u32 m_rate{}, m_channels{};
    u32 m_part{};     // of the chain
    double m_frame{}; // of the part, at its own rate
    SoundFile m_file;
    SoundLevels m_meter;
    u32 m_file_part{};
    xr_vector<float> m_block, m_decoded;

    void seek(double to);
    void unqueue(u32 count);
    u32 decode_block();
    u32 decode_part(float* to, u32 frames);
};
