// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "KeyTimes.h"

#include "xrCore/Threading/ScopeLock.hpp"

#include <algorithm>

namespace xray::devices
{
namespace
{
// A message and a note of the same press are no farther apart.
constexpr u64 SAME_PRESS = 100'000'000;
constexpr size_t MOST_NOTES = 64;
} // namespace

void KeyTimes::note(const u16 key, const bool down, const u64 time)
{
    ScopeLock lock(&m_lock);
    if (m_notes.size() == MOST_NOTES)
        m_notes.erase(m_notes.begin());
    m_notes.push_back({ time, key, down });
}

u64 KeyTimes::of(const u16 key, const bool down, const u64 told)
{
    ScopeLock lock(&m_lock);
    const auto fresh = std::ranges::find_if(m_notes, [told](const Note& note) { return note.time + SAME_PRESS > told; });
    const auto found = std::find_if(fresh, m_notes.end(), [&](const Note& note)
    { return note.key == key && note.down == down && note.time < told + SAME_PRESS; });
    if (found == m_notes.end())
    {
        m_notes.erase(m_notes.begin(), fresh);
        return told;
    }
    // What was noted before it and not asked for is a key another program has kept for itself.
    const u64 time = found->time;
    m_notes.erase(m_notes.begin(), found + 1);
    return time;
}
} // namespace xray::devices
