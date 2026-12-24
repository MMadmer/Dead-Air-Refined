// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "Common/Noncopyable.hpp"
#include "xrCore/xr_types.h"

#include <memory>
#include <span>

// The videos the system itself decodes: MP4, WMV, and WebM where it has the codecs. The picture and the sound of one file
// are read apart from each other, each at its own pace. A system without such decoders opens none.
namespace Platform
{
// A file in memory and whoever keeps it there: a decoder may read on for a moment after it was let go.
struct FileBytes
{
    std::span<const u8> data;
    std::shared_ptr<const void> owner;
};

enum class VideoStep : u8
{
    Next, // there is one
    End,
    Failed,
};

// Belongs to one thread from the opening to the end.
class VideoPicture final : Noncopyable
{
public:
    VideoPicture();
    ~VideoPicture();

    [[nodiscard]] bool open(const FileBytes& file);

    // Of the frame that was read last; one may differ from the one before.
    [[nodiscard]] u32 width() const;
    [[nodiscard]] u32 height() const;
    // How long the whole file is, in seconds; 0 when it does not say.
    [[nodiscard]] double length() const;

    [[nodiscard]] VideoStep next();
    // When the frame is due, in seconds from the beginning.
    [[nodiscard]] double time() const;
    // width() x height() pixels, R in the lowest byte and A full, the top row first.
    [[nodiscard]] bool copy(u32* pixels) const;
    [[nodiscard]] bool rewind();

private:
    struct State;
    std::unique_ptr<State> m_state;
};

// Belongs to one thread from the opening to the end.
class VideoSound final : Noncopyable
{
public:
    VideoSound();
    ~VideoSound();

    // False without a track of sound as well.
    [[nodiscard]] bool open(const FileBytes& file);

    // Of the samples that were read last; they may differ from those before.
    [[nodiscard]] u32 rate() const;
    [[nodiscard]] u32 channels() const;
    // Where the channels belong, a bit for each in their order: front left, front right, front centre, the low
    // frequencies, back left, back right, front left of centre, front right of centre, back centre, side left, side
    // right... 0 when the file does not say.
    [[nodiscard]] u32 speakers() const;

    [[nodiscard]] VideoStep next();
    // Interleaved; until the next ones are read.
    [[nodiscard]] std::span<const float> samples() const;
    // When the first of them is due, in seconds from the beginning.
    [[nodiscard]] double time() const;
    [[nodiscard]] bool rewind();

private:
    struct State;
    std::unique_ptr<State> m_state;
};
} // namespace Platform
