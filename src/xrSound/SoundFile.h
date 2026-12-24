// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "Common/Noncopyable.hpp"

#include <vorbis/vorbisfile.h>

#include <algorithm>
#include <span>

// What of the ends of a recording is no part of it, in frames.
struct SoundCut
{
    u16 head{}, tail{};

    [[nodiscard]] SoundCut with(const SoundCut& other) const
    {
        return { std::max(head, other.head), std::max(tail, other.tail) };
    }
    bool operator==(const SoundCut&) const = default;
};

// The samples of an Ogg Vorbis file, read in frames: a frame is one sample of every channel.
class SoundFile final : Noncopyable
{
public:
    static constexpr u32 MAX_CHANNELS = 2;

    ~SoundFile() { close(); }

    // `path` is the whole one. False, with the reason in the log, for what cannot be played: no Vorbis, more channels
    // than two, no length.
    bool open(pcstr path);
    void close();
    [[nodiscard]] bool is_open() const { return m_reader; }

    [[nodiscard]] u32 rate() const { return m_rate; }
    [[nodiscard]] u32 channels() const { return m_channels; }
    [[nodiscard]] u32 frames() const { return m_frames; }
    // The first comment, where the game keeps the parameters of a sound; empty without one.
    [[nodiscard]] std::span<const u8> comment() const;
    // The value of a comment that has a name; null without one.
    [[nodiscard]] pcstr comment(pcstr name) const;

    // That much of its ends is silence from now on.
    void cut(const SoundCut& cut) { m_cut = cut; }
    void seek(u32 frame);
    // Interleaved, and as loud as it was made: a wave may go over the full scale.
    // Fewer than `count` only where the file ends or cannot be read on.
    u32 read(float* samples, u32 count);

private:
    OggVorbis_File m_vorbis{};
    IReader* m_reader{};
    u32 m_rate{}, m_channels{}, m_frames{};
    SoundCut m_cut;

    void silence_ends(float* samples, u32 first, u32 count) const;
};
