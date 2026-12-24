// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The free and the taken ranges of device memory blocks, kept outside the memory itself. Free ranges hang in bins by
// size - every power of two is cut into 32 -, and a bit a bin says which of them hold anything: a request finds its bin
// by arithmetic and the next one with room by a bit scan, whatever the number of blocks. A range knows its neighbours, so
// one given back joins them at once.
#pragma once

#include <array>
#include <bit>
#include <cstdint>
#include <iterator>
#include <vector>

namespace gvk::impl
{
class MemoryRanges
{
public:
    static constexpr std::uint32_t kNone = ~0u;
    // Sizes and offsets are multiples of the grain: every buffer's alignment is met without a hole before it.
    static constexpr std::uint64_t kGrain = 256;
    static constexpr std::uint64_t kLargestBlock = kGrain << 27;

    static constexpr std::uint64_t Rounded(std::uint64_t bytes) { return (bytes + kGrain - 1) & ~(kGrain - 1); }

    struct Place
    {
        std::uint32_t range = kNone; // what Give takes back
        std::uint32_t block = kNone;
        std::uint64_t offset = 0;
    };

    MemoryRanges() { m_bins.fill(kNone); }

    // A block of `bytes` (a multiple of the grain, kLargestBlock at most) that is free as a whole. `block` is the caller's
    // name for it. Answers the block's first range, which stays its first for as long as the block is here.
    std::uint32_t Add(std::uint32_t block, std::uint64_t bytes)
    {
        const std::uint32_t range = Make();
        Range& r = m_ranges[range];
        r.block = block;
        r.count = Units(bytes);
        Hang(range);
        return range;
    }

    // The block with this first range goes; it must be free as a whole.
    void Remove(std::uint32_t first)
    {
        if (m_ranges[first].hung)
            Unhang(first);
        if (m_ranges[first].block == m_closed)
            m_closed = kNone;
        Drop(first);
    }

    // The free range that leaves the least over, among those of the smallest bin that has room.
    bool Take(std::uint64_t bytes, std::uint64_t alignment, Place& out)
    {
        const std::uint32_t count = Units(bytes);
        const std::uint32_t align = alignment > kGrain ? Units(alignment) : 1;
        std::uint32_t best = kNone, bestSpare = kNone;
        for (std::uint32_t bin = NextBin(BinOf(count)); bin != kNone && best == kNone; bin = NextBin(bin + 1))
        {
            for (std::uint32_t range = m_bins[bin]; range != kNone && bestSpare; range = m_ranges[range].next)
            {
                const Range& r = m_ranges[range];
                const std::uint32_t head = Aligned(r.at, align) - r.at;
                if (r.count < count || r.count - count < head)
                    continue;
                if (const std::uint32_t spare = r.count - count; spare < bestSpare)
                {
                    best = range;
                    bestSpare = spare;
                }
            }
        }
        if (best == kNone)
            return false;

        Unhang(best);
        if (const std::uint32_t head = Aligned(m_ranges[best].at, align) - m_ranges[best].at)
        {
            const std::uint32_t rest = Split(best, head);
            Hang(best);
            best = rest;
        }
        if (m_ranges[best].count > count)
            Hang(Split(best, count));
        m_ranges[best].free = false;
        out.range = best;
        out.block = m_ranges[best].block;
        out.offset = m_ranges[best].at * kGrain;
        return true;
    }

    // Gives a range of Take back. Answers whether its block is free as a whole now.
    bool Give(std::uint32_t range)
    {
        m_ranges[range].free = true;
        if (const std::uint32_t after = m_ranges[range].after; after != kNone && m_ranges[after].free)
            Join(range, after);
        if (const std::uint32_t before = m_ranges[range].before; before != kNone && m_ranges[before].free)
        {
            Join(before, range);
            range = before;
        }
        Hang(range);
        return m_ranges[range].before == kNone && m_ranges[range].after == kNone;
    }

    // Nothing is taken from this block (its first range) until Open. One block at a time.
    void Close(std::uint32_t first)
    {
        m_closed = m_ranges[first].block;
        for (std::uint32_t range = first; range != kNone; range = m_ranges[range].after)
            if (m_ranges[range].hung)
                Unhang(range);
    }
    void Open(std::uint32_t first)
    {
        m_closed = kNone;
        for (std::uint32_t range = first; range != kNone; range = m_ranges[range].after)
            if (m_ranges[range].free && !m_ranges[range].hung)
                Hang(range);
    }

    // see(block, offset, size) for every range Take may use.
    template <class See>
    void EachFree(See&& see) const
    {
        for (std::uint32_t bin = NextBin(0); bin != kNone; bin = NextBin(bin + 1))
            for (std::uint32_t range = m_bins[bin]; range != kNone; range = m_ranges[range].next)
                see(m_ranges[range].block, m_ranges[range].at * kGrain, m_ranges[range].count * kGrain);
    }

private:
    struct Range
    {
        std::uint32_t block = kNone;
        std::uint32_t at = 0, count = 0;              // in grains
        std::uint32_t before = kNone, after = kNone;  // neighbours in the block
        std::uint32_t prev = kNone, next = kNone;     // in the bin; next: the unused ranges too
        bool free = true;
        bool hung = false; // it is in its bin
    };

    static constexpr std::uint32_t kSteps = 32;
    static constexpr std::uint32_t kBins = kSteps * 24; // up to 2^28 - 1 grains
    static constexpr std::uint32_t kWord = 64;

    static std::uint32_t Units(std::uint64_t bytes) { return std::uint32_t((bytes + kGrain - 1) / kGrain); }
    static std::uint32_t Aligned(std::uint32_t at, std::uint32_t align) { return (at + align - 1) & ~(align - 1); }

    static std::uint32_t BinOf(std::uint32_t count)
    {
        if (count < kSteps)
            return count;
        const std::uint32_t log = std::uint32_t(std::bit_width(count)) - 1;
        return (log - 4) * kSteps + ((count >> (log - 5)) & (kSteps - 1));
    }

    // The first bin from `bin` on that holds anything.
    std::uint32_t NextBin(std::uint32_t bin) const
    {
        if (bin >= kBins)
            return kNone;
        std::uint32_t word = bin / kWord;
        std::uint64_t bits = m_full[word] & (~0ull << (bin % kWord));
        while (!bits)
        {
            if (++word == std::size(m_full))
                return kNone;
            bits = m_full[word];
        }
        return word * kWord + std::uint32_t(std::countr_zero(bits));
    }

    std::uint32_t Make()
    {
        if (m_unused == kNone)
        {
            m_ranges.emplace_back();
            return std::uint32_t(m_ranges.size()) - 1;
        }
        const std::uint32_t range = m_unused;
        m_unused = m_ranges[range].next;
        m_ranges[range] = {};
        return range;
    }

    void Drop(std::uint32_t range)
    {
        m_ranges[range] = {};
        m_ranges[range].free = false;
        m_ranges[range].next = m_unused;
        m_unused = range;
    }

    void Hang(std::uint32_t range)
    {
        Range& r = m_ranges[range];
        if (r.block == m_closed)
            return;
        const std::uint32_t bin = BinOf(r.count);
        r.prev = kNone;
        r.next = m_bins[bin];
        r.hung = true;
        if (r.next != kNone)
            m_ranges[r.next].prev = range;
        m_bins[bin] = range;
        m_full[bin / kWord] |= 1ull << (bin % kWord);
    }

    void Unhang(std::uint32_t range)
    {
        Range& r = m_ranges[range];
        const std::uint32_t bin = BinOf(r.count);
        if (r.next != kNone)
            m_ranges[r.next].prev = r.prev;
        if (r.prev != kNone)
            m_ranges[r.prev].next = r.next;
        else if ((m_bins[bin] = r.next) == kNone)
            m_full[bin / kWord] &= ~(1ull << (bin % kWord));
        r.prev = r.next = kNone;
        r.hung = false;
    }

    // Leaves the first `count` grains of a range to it and answers the range of the rest. Neither is in a bin.
    std::uint32_t Split(std::uint32_t range, std::uint32_t count)
    {
        const std::uint32_t rest = Make();
        Range& r = m_ranges[range];
        Range& tail = m_ranges[rest];
        tail.block = r.block;
        tail.at = r.at + count;
        tail.count = r.count - count;
        tail.before = range;
        tail.after = r.after;
        if (tail.after != kNone)
            m_ranges[tail.after].before = rest;
        r.after = rest;
        r.count = count;
        return rest;
    }

    // A free range takes in the free one after it. Neither is in a bin afterwards.
    void Join(std::uint32_t range, std::uint32_t after)
    {
        if (m_ranges[range].hung)
            Unhang(range);
        if (m_ranges[after].hung)
            Unhang(after);
        Range& r = m_ranges[range];
        r.count += m_ranges[after].count;
        r.after = m_ranges[after].after;
        if (r.after != kNone)
            m_ranges[r.after].before = range;
        Drop(after);
    }

    std::vector<Range> m_ranges;
    std::uint32_t m_unused = kNone;
    std::uint32_t m_closed = kNone;
    std::array<std::uint32_t, kBins> m_bins;
    std::uint64_t m_full[kBins / kWord]{};
};
} // namespace gvk::impl
