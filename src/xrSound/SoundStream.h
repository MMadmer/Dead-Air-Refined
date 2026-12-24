// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "SoundFeed.h"
#include "SoundFile.h"
#include "SoundLevels.h"
#include "SoundRender_Source.h"

#include <AL/al.h>

#include <array>

// Plays a chain, or what is fed to it, through an OpenAL source from a queue of blocks the mixer's thread gets ready.
// The tenth of a second at the front is heard as soon as it is there, what is behind it covers a disk that is busy with
// something else.
// Its wave has no step in it that the recordings do not have: not where the sound begins and ends, not where a part
// follows another, not where a loop begins again. The findings of every part are known by then.
class SoundStream final : Noncopyable
{
public:
    static constexpr u32 BLOCKS = 15;
    static constexpr float BLOCK = .1f; // seconds

    void open(ALuint source, const SoundChain& chain, double from, bool looped);
    void open(ALuint source, SoundFeed& feed);
    // There is enough in it for a block.
    [[nodiscard]] static bool has_block(const SoundFeed& feed) { return feed.ahead() >= u32(feed.rate() * BLOCK); }
    // The source is stopped by then and holds no buffer.
    void close();

    // Once a tick: what has been heard makes room.
    void update();
    // One block more, after which a source that ran dry goes on. False when there is no room or nothing more to come.
    bool feed();

    // The blocks that are decoded and not heard yet.
    [[nodiscard]] u32 ahead() const { return m_queued; }
    // There is room for one more, and something to put in it.
    [[nodiscard]] bool wants() const { return !m_over && m_queued < BLOCKS && (!m_feed || has_block(*m_feed)); }
    // The last block of the sound is decoded.
    [[nodiscard]] bool over() const { return m_over; }
    [[nodiscard]] u32 channels() const { return m_channels; }
    // Seconds in the queue, the block that is heard at the moment whole, to where the sound ends: the step it lets go
    // of comes after that, and what goes on from its last sample goes on without one.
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

    SoundFeed* m_feed{};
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

    using Frame = std::array<float, SoundFile::MAX_CHANNELS>;
    enum class Joint : u8
    {
        None,
        Start, // what comes next is the first the listener hears of it
        Seam,  // or follows another end
    };
    Joint m_joint{};
    Frame m_last{};     // sample of each channel so far,
    Frame m_steepest{}; // and the largest step between two of the last few
    Frame m_step{};     // that is being let go,
    u32 m_step_at{};    // so far
    u32 m_behind{};     // frames in the queue that come after the end

    void begin(ALuint source, u32 rate, u32 channels);
    void seek(double to);
    void unqueue(u32 count);
    u32 decode_block();
    u32 decode_part(float* to, u32 frames);
    void join(u32 at, u32 frames);
    void let_go(u32 at, u32 frames);
    void remember(u32 frames);
};
