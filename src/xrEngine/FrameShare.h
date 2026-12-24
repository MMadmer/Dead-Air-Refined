// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include <algorithm>

// How many of those who wait a frame takes: as many as fit into its share by what each of the last ones took, and one at
// least.
class FrameShare
{
    float m_seconds;
    float m_each{ 0.0001f };

public:
    explicit FrameShare(const float seconds) : m_seconds(seconds) {}

    [[nodiscard]] size_t of(const size_t waiting) const
    {
        return std::min(std::max<size_t>(size_t(m_seconds / m_each), 1), waiting);
    }

    // A dear one is believed at once and cheap ones by halves: the next may be dear again.
    void took(const float seconds, const size_t count)
    {
        m_each = std::max({ seconds / float(count), m_each * 0.5f, 1.e-6f });
    }
};
