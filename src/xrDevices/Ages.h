// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "Event.h"

#include "xrCommon/xr_vector.h"

#include <algorithm>
#include <array>

namespace xray::devices
{
// How old the events of a device were when the game heard them, over the last five to ten seconds.
class Ages
{
public:
    struct Told
    {
        u32 events{};
        float average{}, most{}; // milliseconds
    };

    void heard(const u64 happened, const u64 now)
    {
        turn(now);
        Span& span = m_spans[0];
        const u64 age = now > happened ? now - happened : 0;
        ++span.events;
        span.sum += age;
        span.most = std::max(span.most, age);
    }

    [[nodiscard]] Told tell(const u64 now)
    {
        turn(now);
        const u32 events = m_spans[0].events + m_spans[1].events;
        if (!events)
            return {};
        return { events, float(double(m_spans[0].sum + m_spans[1].sum) / events * 1e-6),
            float(double(std::max(m_spans[0].most, m_spans[1].most)) * 1e-6) };
    }

private:
    static constexpr u64 LENGTH = 5'000'000'000;

    struct Span
    {
        u32 events{};
        u64 sum{}, most{};
    };
    std::array<Span, 2> m_spans; // the one that goes on, the one before it
    u64 m_begun{};

    void turn(const u64 now)
    {
        if (now < m_begun + LENGTH)
            return;
        m_spans[1] = now < m_begun + 2 * LENGTH ? m_spans[0] : Span{};
        m_spans[0] = {};
        m_begun = now;
    }
};
} // namespace xray::devices
