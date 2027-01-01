// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How far a scope of variable magnification is turned while aiming: from its own, the greatest, down to a part of it.
#pragma once

#include "xrCore/Tuning.h"

#include <algorithm>

namespace combat
{
// configs\engine\weapons.ltx.
struct ZoomRules
{
    float least, span, steps;

    void Read(const Tuning::Section& in)
    {
        in(least, "least");
        in(span, "span");
        in(steps, "steps", 1.f);
    }
};
inline const Tuning::Table<ZoomRules> g_zoom_range{"engine_weapon_zoom_range"};

class ZoomRange
{
    float m_least, m_greatest, m_step;

public:
    explicit ZoomRange(float scope)
        : m_least(std::min(g_zoom_range->least * scope, scope)), m_greatest(scope),
          m_step(std::max((scope - 1.f) * g_zoom_range->span / g_zoom_range->steps, 0.f))
    {
    }

    [[nodiscard]] float held(float zoom) const { return std::clamp(zoom, m_least, m_greatest); }
    [[nodiscard]] float stronger(float zoom) const { return held(zoom + m_step); }
    [[nodiscard]] float weaker(float zoom) const { return held(zoom - m_step); }
};
} // namespace combat
