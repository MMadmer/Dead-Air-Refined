// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The descriptor sets a context wrote, found by their contents: the same bindings take the same set frame after frame.
// The contents are handles, and the driver may give the handle of a dead object to a new one. So a handle is destroyed
// kHandleFrames after its object went (LateHandles), and a set nothing asked for in kSetIdleFrames is written again
// before it is bound: whatever set still names the dead object is that old by then.
#pragma once

#include "Common/Compiler.inl"

#include <cstdint>
#include <cstring>
#include <vector>

#include <parallel_hashmap/phmap.h>

namespace gvk::impl
{
// A table whose key is a hash of what the value was made from: nothing is left to mix.
struct KeyIsHash
{
    size_t operator()(std::uint64_t key) const noexcept { return key; }
};
template <class Value>
using ByHash = phmap::flat_hash_map<std::uint64_t, Value, KeyIsHash>;

// The halves of a 64 by 64 bit product, folded into one word.
inline std::uint64_t FoldedProduct(std::uint64_t a, std::uint64_t b)
{
#ifdef _MSC_VER
    std::uint64_t high;
    const std::uint64_t low = _umul128(a, b, &high);
    return low ^ high;
#else
    const auto product = static_cast<unsigned __int128>(a) * b;
    return std::uint64_t(product) ^ std::uint64_t(product >> 64);
#endif
}

// A key of contents that never leaves the memory of this run (Hash64 is for what is stored): three products side by
// side take 48 bytes at a time. `bytes` is a multiple of 8.
inline std::uint64_t ContentsKey(const void* contents, size_t bytes, std::uint64_t seed)
{
    constexpr std::uint64_t kA = 0xa0761d6478bd642full, kB = 0xe7037ed1a0b428dbull, kC = 0x8ebc6af09c88c6e3ull;
    const auto* at = static_cast<const unsigned char*>(contents);
    const auto word = [&at](size_t n) {
        std::uint64_t value;
        std::memcpy(&value, at + n * sizeof(value), sizeof(value));
        return value;
    };
    std::uint64_t a = seed ^ bytes, b = seed ^ kB, c = seed ^ kC;
    size_t left = bytes / sizeof(std::uint64_t);
    for (; left >= 6; left -= 6, at += 6 * sizeof(std::uint64_t))
    {
        a = FoldedProduct(word(0) ^ kA, word(1) ^ a);
        b = FoldedProduct(word(2) ^ kB, word(3) ^ b);
        c = FoldedProduct(word(4) ^ kC, word(5) ^ c);
    }
    for (; left; --left, at += sizeof(std::uint64_t))
        a = FoldedProduct(word(0) ^ kA, a ^ kB);
    return FoldedProduct(FoldedProduct(a ^ kA, b ^ kB) ^ c, kC);
}

// The card is long done with a set of this age: the frames in flight and those recorded ahead are a handful.
constexpr std::uint32_t kSetIdleFrames = 60;
constexpr std::uint32_t kHandleFrames = kSetIdleFrames + 2;

template <class Set, class Layout, class Item>
class SetCache
{
public:
    void Reserve(size_t sets) { m_index.reserve(sets); }

    // The set with these contents, else an idle one of the layout that takes them, else none: the caller makes one and
    // Adds it. `write`: the contents have to be written into the set. A layout has one count of items.
    Set Find(std::uint64_t key, Layout layout, const Item* items, std::uint32_t count, std::uint64_t frame, bool& write)
    {
        if (const auto known = m_index.find(key); known != m_index.end())
        {
            // Two contents may share a hash: the set is this one's when the items are.
            Entry& e = m_entries[known->second];
            if (e.layout == layout && !std::memcmp(m_items.data() + e.first, items, count * sizeof(Item)))
            {
                write = frame - e.used > kSetIdleFrames;
                e.used = frame;
                return e.set;
            }
        }
        write = true;
        const auto found = m_rings.find(layout);
        if (found == m_rings.end())
            return {};
        Ring& ring = found->second;
        // A few sets a time, so the idle ones are met long before the layout holds many of them.
        for (std::uint32_t look = 0; look < kLooks && look < ring.entries.size(); ++look)
        {
            ring.hand = (ring.hand + 1) % std::uint32_t(ring.entries.size());
            const std::uint32_t index = ring.entries[ring.hand];
            Entry& e = m_entries[index];
            if (frame - e.used <= kSetIdleFrames)
                continue;
            if (const auto old = m_index.find(e.key); old != m_index.end() && old->second == index)
                m_index.erase(old);
            e.key = key;
            e.used = frame;
            std::memcpy(m_items.data() + e.first, items, count * sizeof(Item));
            m_index.insert_or_assign(key, index);
            return e.set;
        }
        return {};
    }

    void Add(Set set, std::uint64_t key, Layout layout, const Item* items, std::uint32_t count, std::uint64_t frame)
    {
        const std::uint32_t index = std::uint32_t(m_entries.size());
        const size_t first = m_items.size();
        m_items.insert(m_items.end(), items, items + count);
        m_entries.push_back({key, frame, set, layout, first});
        m_rings[layout].entries.push_back(index);
        m_index.insert_or_assign(key, index);
    }

    size_t Size() const { return m_entries.size(); }

private:
    static constexpr std::uint32_t kLooks = 4;

    struct Entry
    {
        std::uint64_t key;
        std::uint64_t used; // the frame it was last asked for
        Set set;
        Layout layout;
        size_t first; // its items in m_items
    };
    struct Ring
    {
        std::vector<std::uint32_t> entries;
        std::uint32_t hand = 0;
    };

    ByHash<std::uint32_t> m_index;
    std::vector<Entry> m_entries;
    std::vector<Item> m_items;
    phmap::flat_hash_map<Layout, Ring> m_rings;
};
} // namespace gvk::impl
