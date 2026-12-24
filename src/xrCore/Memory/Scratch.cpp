// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "xrCore/Memory/Scratch.h"

namespace
{
constexpr size_t SCRATCH_BLOCK = 256 * 1024;
// A thread that has closed its scopes holds one block of no more than this.
constexpr size_t SCRATCH_KEPT = 1024 * 1024;

#ifdef DEBUG
constexpr int SCRATCH_GIVEN_BACK = 0xDD;
#endif
} // namespace

struct alignas(ScratchScope::ALIGNMENT) ScratchScope::Block
{
    Block* below;
    size_t size;
    std::byte* top; // of what was taken when the next block came

    std::byte* begin() { return reinterpret_cast<std::byte*>(this + 1); }
    std::byte* end() { return begin() + size; }
};

struct ScratchScope::Arena
{
    Block* block; // the one room is taken from, over those that are full
    Block* spare; // an empty one for the next need
    std::byte* top;
    std::byte* end;
    u32 scopes;

    static void give_up(Block* const of_no_use) noexcept
    {
        if (of_no_use)
            Memory.mem_free(of_no_use, alignof(Block));
    }

    void add_block(const size_t least)
    {
        // Constructed by the first block of the thread, so that a thread that never asks for one has nothing to end with.
        struct Keeper
        {
            Arena& arena;
            ~Keeper() { give_up(std::exchange(arena.spare, nullptr)); }
        };
        thread_local const Keeper keeper{*this};

        if (block)
            block->top = top;
        Block* added = std::exchange(spare, nullptr);
        if (!added || added->size < least)
        {
            give_up(added);
            const size_t size = std::max({least, SCRATCH_BLOCK, block ? block->size * 2 : 0});
            added = static_cast<Block*>(Memory.mem_alloc(sizeof(Block) + size, alignof(Block)));
            added->size = size;
        }
        added->below = block;
        block = added;
        top = added->begin();
        end = added->end();
    }

    // Back to where a scope found it.
    void rewind(Block* const to_block, std::byte* const to_top) noexcept
    {
        if (block)
            block->top = top;
        // The outermost scope finds no block and leaves none: the largest that may be kept is the spare one.
        const size_t most = to_block ? ~size_t(0) : SCRATCH_KEPT;
        while (block != to_block)
        {
            Block* const emptied = std::exchange(block, block->below);
#ifdef DEBUG
            std::memset(emptied->begin(), SCRATCH_GIVEN_BACK, emptied->top - emptied->begin());
#endif
            if (spare && (spare->size > most || (emptied->size <= most && spare->size < emptied->size)))
                give_up(std::exchange(spare, nullptr));
            if (spare || emptied->size > most)
                give_up(emptied);
            else
                spare = emptied;
        }
#ifdef DEBUG
        if (block)
            std::memset(to_top, SCRATCH_GIVEN_BACK, block->top - to_top);
#endif
        top = to_top;
        end = block ? block->end() : nullptr;
    }
};

ScratchScope::Arena& ScratchScope::of_thread() noexcept
{
    static constinit thread_local Arena arena{};
    return arena;
}

ScratchScope::ScratchScope() noexcept
    : m_arena(of_thread()), m_block(m_arena.block), m_top(m_arena.top), m_depth(++m_arena.scopes)
{
}

ScratchScope::~ScratchScope()
{
    check();
    m_arena.rewind(m_block, m_top);
    --m_arena.scopes;
}

void ScratchScope::check() const
{
    R_ASSERT2(&m_arena == &of_thread() && m_depth == m_arena.scopes, "Scratch memory is used by a scope that is not the last one opened on its thread");
}

void* ScratchScope::take(const size_t bytes, const size_t alignment) const
{
    check();
    VERIFY(alignment && alignment <= ALIGNMENT && !(alignment & (alignment - 1)));
    const auto aligned = [this, alignment] { return (reinterpret_cast<uintptr_t>(m_arena.top) + alignment - 1) & ~uintptr_t(alignment - 1); };
    uintptr_t place = aligned();
    const uintptr_t end = reinterpret_cast<uintptr_t>(m_arena.end);
    if (place > end || end - place < bytes)
    {
        m_arena.add_block(bytes);
        place = aligned();
    }
    std::byte* const room = reinterpret_cast<std::byte*>(place);
    m_arena.top = room + bytes;
    return room;
}

bool ScratchScope::extend(const void* const end, const size_t bytes) const
{
    check();
    if (end != m_arena.top || size_t(m_arena.end - m_arena.top) < bytes)
        return false;
    m_arena.top += bytes;
    return true;
}
