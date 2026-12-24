// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What is worked out of a level is kept in tiles, each made when somebody first asks for it: a level nobody asks about
// costs nothing. Whoever owns the store makes the tiles that are asked for and gives them to it between the questions, and
// those nobody has looked at for the longest go when there is no room for all. Every tile knows when it became another, so
// only those who go by it look for something else.
#pragma once

#include "xrCore/xrCore.h"
#include "xrCore/Threading/ScopeLock.hpp"
#include "xrCommon/xr_vector.h"

#include <algorithm>
#include <atomic>
#include <functional>
#include <memory>

namespace Nav
{
inline constexpr size_t AnyRoom = size_t(-1);

template <typename Content>
class TileStore
{
public:
    // `room` is the memory for what the tiles hold, in bytes, or AnyRoom.
    TileStore(const u32 count, const size_t room) : m_room(room), m_tiles(std::make_unique<Tile[]>(count)) {}
    TileStore(const TileStore&) = delete;

    // ---- Asked from any thread ----

    // What a tile holds, or null while that is not known. What is unknown is asked for by asking.
    const Content* look(const u32 index) const
    {
        const Tile& tile = m_tiles[index];
        if (tile.looked_at.load(std::memory_order_relaxed) != m_time)
            tile.looked_at.store(m_time, std::memory_order_relaxed);
        if (tile.is_known)
            return &tile.content;
        want(index);
        return nullptr;
    }
    void want(const u32 index) const
    {
        const Tile& tile = m_tiles[index];
        if (!tile.being_made && !tile.wanted.load(std::memory_order_relaxed) && !tile.wanted.exchange(true, std::memory_order_relaxed))
            ask_for(index);
    }

    // Grows whenever a tile somebody may go by has become another.
    u32 changes() const { return m_changes; }
    // Whether a tile is still what it was when there had been so many changes.
    bool is_same(const u32 index, const u32 since) const { return m_tiles[index].changed_at <= since; }

    // ---- The owner's, on the game thread ----

    // Those somebody has asked for, the longest waiting first and no more than `most`. They are the owner's to make and to
    // adopt.
    void take_wanted(xr_vector<u32>& tiles, const u32 most)
    {
        ++m_time;
        tiles.clear();
        const ScopeLock lock(&m_lock);
        size_t taken = 0;
        for (; taken < m_wanted.size() && tiles.size() < most; ++taken)
        {
            // One that was dropped and asked for again is there twice.
            const u32 index = m_wanted[taken];
            Tile& tile = m_tiles[index];
            if (tile.being_made || !tile.wanted.exchange(false, std::memory_order_relaxed))
                continue;
            tile.being_made = true;
            tiles.push_back(index);
        }
        m_wanted.erase(m_wanted.begin(), m_wanted.begin() + ptrdiff_t(taken));
    }

    // `memory` is what the content takes, in bytes.
    void adopt(const u32 index, Content content, const size_t memory)
    {
        Tile& tile = m_tiles[index];
        if (tile.is_known)
        {
            tile.changed_at = ++m_changes;
            m_memory -= tile.memory;
        }
        else
        {
            tile.is_known = true;
            tile.looked_at.store(m_time, std::memory_order_relaxed);
            m_known.push_back(index);
        }
        tile.content = std::move(content);
        tile.memory = memory;
        m_memory += memory;
        tile.being_made = false;
        // The level has changed there while it was being made.
        if (tile.wanted.load(std::memory_order_relaxed))
            ask_for(index);
        make_room();
    }

    // The level is another one there. What is known stays as it was until the tile is made again; what is not may have been
    // known to somebody who still goes by it.
    void changed(const u32 index)
    {
        Tile& tile = m_tiles[index];
        if (!tile.is_known)
            tile.changed_at = ++m_changes;
        if (tile.being_made)
            tile.wanted.store(true, std::memory_order_relaxed);
        else if (tile.is_known)
            want(index);
    }

    u32 known() const { return u32(m_known.size()); }
    size_t memory() const { return m_memory; }

private:
    struct Tile
    {
        Content content{};
        size_t memory{};
        mutable std::atomic<u32> looked_at{};
        u32 changed_at{};
        mutable std::atomic<bool> wanted{};
        bool is_known{};
        bool being_made{};
    };

    const size_t m_room;
    std::unique_ptr<Tile[]> m_tiles;
    mutable Lock m_lock;
    mutable xr_vector<u32> m_wanted; // in the order they were asked for
    xr_vector<u32> m_known;
    size_t m_memory{};
    u32 m_time{}; // grows with every round of the owner
    u32 m_changes{};

    void ask_for(const u32 index) const
    {
        const ScopeLock lock(&m_lock);
        m_wanted.push_back(index);
    }

    void make_room()
    {
        if (m_memory <= m_room)
            return;
        // Some more than has to go, or the next tile would look for the oldest again.
        const size_t left = m_room - m_room / 8;
        std::ranges::sort(m_known, std::ranges::greater{},
            [this](const u32 index) { return m_tiles[index].looked_at.load(std::memory_order_relaxed); });
        while (m_memory > left && !m_known.empty())
        {
            Tile& tile = m_tiles[m_known.back()];
            // A question that is being worked at needs what it looked at in the last round: that stays, whatever it takes.
            if (m_time - tile.looked_at.load(std::memory_order_relaxed) <= 1)
                return;
            m_known.pop_back();
            m_memory -= tile.memory;
            tile.content = Content();
            tile.memory = 0;
            tile.is_known = false;
            // The level has changed there, and those who go by what it was have not heard of it yet.
            if (tile.wanted.exchange(false, std::memory_order_relaxed) || tile.being_made)
                tile.changed_at = ++m_changes;
        }
    }
};

// Whether some tiles are still what they were when their store had changed `since` times. They are looked at only when it
// has changed again, by `are_same`, and once for each time.
template <typename AreSame>
bool still_holds(const u32 changes, u32& since, const AreSame& are_same)
{
    if (since != changes && !are_same())
        return false;
    since = changes;
    return true;
}
} // namespace Nav
