// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "Common/Noncopyable.hpp"
#include "xrCore/Platform/VideoFile.h"

#include <memory>

namespace Platform
{
// The pictures of an AVI by their numbers: the codecs installed in Windows decode them, FFmpeg elsewhere. Belongs to one
// thread.
class AviFrames final : Noncopyable
{
public:
    AviFrames();
    ~AviFrames();

    [[nodiscard]] bool open(const FileBytes& file);

    [[nodiscard]] u32 width() const;
    [[nodiscard]] u32 height() const;
    [[nodiscard]] u32 count() const; // one at least
    [[nodiscard]] double rate() const; // a second

    // Goes to that frame, by the ones between them where it needs them. What does not decode leaves the picture before it.
    void show(u32 frame);
    // width() x height() pixels, B in the lowest byte, the bottom row first. They may be changed until the next frame.
    [[nodiscard]] u32* pixels() const;

private:
    struct State;
    std::unique_ptr<State> m_state;
};
} // namespace Platform
