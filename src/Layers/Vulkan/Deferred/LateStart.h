// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include <algorithm>

namespace xray::render
{
// Where a frame waits for the card to finish the frame before the last. In the middle, ahead of the drawing, the
// simulation is done by then with an input that grows old in the wait. At the start, ahead of the input, nothing grows
// old, but the simulation is no longer done beside the card's work: that is free only while a frame gets from its input
// to the card in less time than the card needs for one.
class LateStart
{
    static constexpr float RoomToBegin = 2.5f, RoomToStay = 1.5f; // ms

    float m_way{}, m_gpu{};
    bool m_on{};

public:
    // What the main thread worked for a frame, how much longer the thread behind it recorded, and what the card did, ms.
    void frame(const float cpu, const float tail, const float gpu)
    {
        // The longest of the last seconds: a frame that takes longer than the others finds the card with work still.
        const float way = cpu + tail;
        m_way = std::max(way, m_way + (way - m_way) * 0.02f);
        m_gpu = m_gpu > 0.f ? m_gpu + (gpu - m_gpu) * 0.1f : gpu;
        m_on = m_gpu - m_way > (m_on ? RoomToStay : RoomToBegin);
    }

    void reset() { *this = {}; }

    [[nodiscard]] bool on() const { return m_on; }
};
} // namespace xray::render
