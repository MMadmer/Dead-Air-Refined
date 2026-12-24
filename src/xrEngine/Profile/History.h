// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCommon/xr_vector.h"

#include <array>
#include <span>

namespace xray::profile
{
// A frame of the program, from its start to the start of the next one, on the clock of CPU::QPC.
struct Frame
{
    u32 number;
    u64 from, to;
};

// A pass of the card, in milliseconds from where the card began the frame. One inside another is deeper.
struct Pass
{
    pcstr name;
    float from, to;
    u32 depth;
};

// What the last frames were. For the primary thread.
class History
{
public:
    void frame_begins(u32 number);

    // The card's passes of a frame. They are known some frames later (CardDelay).
    static constexpr u32 CardDelay = 4;
    void frame_drawn(u32 number, std::span<const Pass> passes);

    // Those that have ended, oldest first.
    [[nodiscard]] xr_vector<Frame> frames() const;
    [[nodiscard]] std::span<const Pass> passes(u32 number) const;

private:
    static constexpr size_t Frames = 1024, Drawn = 128;
    struct Card
    {
        u32 number;
        xr_vector<Pass> passes;
    };

    std::array<Frame, Frames> m_frames{};
    size_t m_begun{};
    std::array<Card, Drawn> m_drawn{};
    size_t m_next{};
};
} // namespace xray::profile
