// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include <array>
#include <span>

// The ids of the objects. A free one is handed out in the order they became free: an id that was given back is the last
// to be somebody else's, and what still names the old owner by it has the longest time to be forgotten.
class ObjectIds
{
public:
    static constexpr u16 Invalid{u16(-1)};

    ObjectIds() { Reset(); }

    // All are free and none was ever given back: they go in their order from 0.
    void Reset();

    // The next one; Invalid when none is left.
    u16 Take();
    // This very one. False when somebody has it.
    bool Take(u16 id);
    void GiveBack(u16 id);

    u32 FreeCount() const { return m_free; }
    // Those that were given back and are free, no more than `limit` of the last, in the order they were given back.
    xr_vector<u16> GivenBack(size_t limit) const;
    // Of `ids` those that are free are given back again in their order: all other free ones are handed out before them.
    void HandOutLast(std::span<const u16> ids);

private:
    bool IsFree(const u16 id) const { return m_next[id] != id; }
    void Unlink(u16 id);

    // The free ones are a ring through Invalid, after which the next to be handed out stands. A taken one names itself.
    std::array<u16, 0x10000> m_next;
    std::array<u16, 0x10000> m_previous;
    u32 m_free;
    u16 m_last_new; // those never given back stand first: the last of them, Invalid when there are none
};
