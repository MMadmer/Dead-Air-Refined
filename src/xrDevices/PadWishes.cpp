// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "PadWishes.h"

#include "xrCore/Threading/ScopeLock.hpp"

#include <algorithm>
#include <utility>

namespace xray::devices
{
namespace
{
// The library ends a vibration by itself, so one that goes on is asked for again before it does.
constexpr u32 SHAKE_LENGTH = 400; // milliseconds
constexpr u64 SHAKE_RENEWAL = 200'000'000;
} // namespace

void PadWishes::use(const u32 pad)
{
    ScopeLock lock(&m_lock);
    if (m_pad == pad)
        return;
    if (m_pad && !m_told.rests())
        m_left.emplace_back(m_pad, m_told);
    m_pad = pad;
    m_rumbles.clear();
    m_triggers.reset();
    m_effects = {};
    m_color.reset();
    m_told = {};
}

void PadWishes::rest()
{
    ScopeLock lock(&m_lock);
    m_rumbles.clear();
    m_triggers.reset();
    m_effects = {};
}

void PadWishes::shake(const float heavy, const float light, const u64 now, const float seconds)
{
    if (seconds <= 0.f)
        return;
    ScopeLock lock(&m_lock);
    if (m_pad)
        m_rumbles.push_back({ heavy, light, now + u64(double(seconds) * 1e9) });
}

void PadWishes::hold_still()
{
    ScopeLock lock(&m_lock);
    m_rumbles.clear();
}

void PadWishes::shake_triggers(const float left, const float right, const float seconds)
{
    ScopeLock lock(&m_lock);
    if (m_pad)
        m_triggers = Shake{ left, right, u32(std::max(seconds, 0.f) * 1000.f) };
}

bool PadWishes::resist(const Effects& effects)
{
    ScopeLock lock(&m_lock);
    return m_pad && std::exchange(m_effects, effects) != effects;
}

bool PadWishes::shine(const u32 color)
{
    ScopeLock lock(&m_lock);
    return m_pad && std::exchange(m_color, color) != color;
}

PadWishes::Orders PadWishes::to_rest(const u32 pad, const Told& told)
{
    Orders orders{ .pad = pad };
    if (told.heavy > 0.f || told.light > 0.f)
        orders.body = Shake{};
    if (told.effects != Effects{})
        orders.effects = Effects{};
    return orders;
}

PadWishes::Orders PadWishes::take(const u64 now)
{
    ScopeLock lock(&m_lock);
    if (!m_left.empty())
    {
        const auto [pad, told] = m_left.back();
        m_left.pop_back();
        return to_rest(pad, told);
    }

    Orders orders{ .pad = m_pad };
    if (!m_pad)
        return orders;

    std::erase_if(m_rumbles, [now](const Rumble& it) { return it.until <= now; });
    float heavy = 0.f, light = 0.f;
    for (const Rumble& it : m_rumbles)
    {
        heavy = std::max(heavy, it.heavy);
        light = std::max(light, it.light);
        orders.again = std::min(orders.again, it.until);
    }
    const bool shakes = heavy > 0.f || light > 0.f;
    if (heavy != m_told.heavy || light != m_told.light || (shakes && now >= m_told.shaken + SHAKE_RENEWAL))
    {
        orders.body = Shake{ heavy, light, shakes ? SHAKE_LENGTH : 0 };
        m_told.heavy = heavy;
        m_told.light = light;
        m_told.shaken = now;
    }
    if (shakes)
        orders.again = std::min(orders.again, m_told.shaken + SHAKE_RENEWAL);

    orders.triggers = std::exchange(m_triggers, std::nullopt);
    if (m_effects != m_told.effects)
        orders.effects = m_told.effects = m_effects;
    if (m_color != m_told.color)
        orders.light = m_told.color = m_color;
    // The one that is played with is the first player's, whichever of them came first.
    if (!std::exchange(m_told.player, true))
        orders.player = 0u;
    return orders;
}
} // namespace xray::devices
