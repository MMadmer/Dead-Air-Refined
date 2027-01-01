// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How far a scope of variable magnification is turned while aiming: from its own, the greatest, down to three tenths of it.
#pragma once

#include <algorithm>

namespace combat
{
class ZoomRange
{
    float m_least, m_greatest, m_step;

public:
    explicit constexpr ZoomRange(float scope)
        : m_least(std::min(0.3f * scope, scope)), m_greatest(scope), m_step(std::max((scope - 1.f) * 0.7f / 3.f, 0.f))
    {
    }

    [[nodiscard]] constexpr float held(float zoom) const { return std::clamp(zoom, m_least, m_greatest); }
    [[nodiscard]] constexpr float stronger(float zoom) const { return held(zoom + m_step); }
    [[nodiscard]] constexpr float weaker(float zoom) const { return held(zoom - m_step); }
};
} // namespace combat
