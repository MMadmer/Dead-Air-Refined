// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "History.h"

#include "xrCore/Cpu.h"

#include <algorithm>

namespace xray::profile
{
void History::frame_begins(const u32 number)
{
    const u64 now = CPU::QPC();
    if (m_begun)
        m_frames[(m_begun - 1) % Frames].to = now;
    m_frames[m_begun++ % Frames] = {number, now, 0};
}

void History::frame_drawn(const u32 number, const std::span<const Pass> passes)
{
    Card& card = m_drawn[m_next++ % Drawn];
    card.number = number;
    card.passes.assign(passes.begin(), passes.end());
}

xr_vector<Frame> History::frames() const
{
    xr_vector<Frame> frames;
    if (m_begun < 2)
        return frames;
    const size_t count = std::min(m_begun, Frames) - 1;
    frames.reserve(count);
    for (size_t i = m_begun - 1 - count; i < m_begun - 1; ++i)
        frames.push_back(m_frames[i % Frames]);
    return frames;
}

std::span<const Pass> History::passes(const u32 number) const
{
    const auto card = std::find_if(m_drawn.begin(), m_drawn.end(), [number](const Card& it) { return it.number == number; });
    return card != m_drawn.end() ? std::span<const Pass>(card->passes) : std::span<const Pass>();
}
} // namespace xray::profile
