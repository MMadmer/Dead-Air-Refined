// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrEngine/Platform/AviFrames.h"

// An AVI that stands for a texture and plays by the clock of the game for as long as it lives. A second file, "<name>_alpha",
// tells in its greys how much of each pixel there is.
class AviFilm
{
public:
    [[nodiscard]] bool Load(pcstr path);

    [[nodiscard]] u32 Width() const { return m_frames.width(); }
    [[nodiscard]] u32 Height() const { return m_frames.height(); }

    // The clock is at another frame than the one Frame() gave last.
    [[nodiscard]] bool NeedUpdate() const { return CalcFrame() != m_shown; }
    // The frame of the clock, Width() x Height() pixels, B in the lowest byte.
    [[nodiscard]] const u32* Frame();

private:
    [[nodiscard]] u32 CalcFrame() const;

    Platform::AviFrames m_frames;
    std::unique_ptr<AviFilm> m_alpha;
    u32 m_start{};
    u32 m_shown{ type_max<u32> };
};
