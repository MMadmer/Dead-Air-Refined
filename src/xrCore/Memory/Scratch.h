// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "Common/Noncopyable.hpp"
#include "xrCore/xr_types.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <memory>
#include <new>
#include <ranges>
#include <type_traits>
#include <utility>

// Memory a thread lends to a function until it returns: for lists that are built, read and forgotten within one call.
// Every thread has an arena of its own, so the function may run on any number of them at once. A thread that waits inside
// a scope runs other tasks meanwhile; their scopes open and close above this one, and what it holds stays as it is.
//
//     const ScratchScope scratch;
//     ScratchVector<u32> runs(scratch);
//
// The room is gone when the scope ends: nothing that outlives the function may keep a pointer into it. In a debug build
// what is given back is overwritten.
class ScratchScope : private Noncopyable
{
    struct Block;
    struct Arena;

    Arena& m_arena;
    // Where the arena stood when the scope opened.
    Block* const m_block;
    std::byte* const m_top;
    const u32 m_depth;

    static Arena& of_thread() noexcept;
    // Room is taken by the scope opened last, on its own thread: what lies above it goes before it does.
    void check() const;

public:
    // The strictest alignment there is room for.
    static constexpr size_t ALIGNMENT = 64;

    ScratchScope() noexcept;
    ~ScratchScope();

    // Bytes of any content.
    [[nodiscard]] void* take(size_t bytes, size_t alignment) const;
    // More bytes right behind the room taken last, which ends at `end`. False when they are not to be had there.
    [[nodiscard]] bool extend(const void* end, size_t bytes) const;
};

// A list in a scratch scope. Lists of one scope may grow in any order; one that is given its room at once, or grows while it
// is the last to have taken any, is never copied.
template <typename T>
class ScratchVector : private Noncopyable
{
    static_assert(std::is_trivially_copyable_v<T>, "a scratch list copies its items as bytes and destroys none");
    static_assert(alignof(T) <= ScratchScope::ALIGNMENT);

    static constexpr size_t FIRST_ROOM = 16;

    const ScratchScope& m_scope;
    T* m_items{};
    size_t m_count{};
    size_t m_room{};

    void grow(const size_t least)
    {
        const size_t room = std::max({least, m_room * 2, FIRST_ROOM});
        if (!m_room || !m_scope.extend(m_items + m_room, (room - m_room) * sizeof(T)))
        {
            T* const items = static_cast<T*>(m_scope.take(room * sizeof(T), alignof(T)));
            if (m_count)
                std::memcpy(static_cast<void*>(items), m_items, m_count * sizeof(T));
            m_items = items;
        }
        m_room = room;
    }

public:
    using value_type = T;
    using size_type = size_t;
    using iterator = T*;
    using const_iterator = const T*;

    explicit ScratchVector(const ScratchScope& scope, const size_t room = 0) : m_scope(scope)
    {
        if (room)
            grow(room);
    }

    [[nodiscard]] bool empty() const { return !m_count; }
    [[nodiscard]] size_t size() const { return m_count; }
    [[nodiscard]] size_t capacity() const { return m_room; }

    T* data() { return m_items; }
    const T* data() const { return m_items; }
    T* begin() { return m_items; }
    const T* begin() const { return m_items; }
    T* end() { return m_items + m_count; }
    const T* end() const { return m_items + m_count; }

    T& operator[](const size_t index) { return m_items[index]; }
    const T& operator[](const size_t index) const { return m_items[index]; }
    T& back() { return m_items[m_count - 1]; }
    const T& back() const { return m_items[m_count - 1]; }

    template <typename... Args>
    T& emplace_back(Args&&... args)
    {
        // Made first: it may be a copy of an item that is about to move.
        const T item(std::forward<Args>(args)...);
        if (m_count == m_room)
            grow(m_count + 1);
        return *::new (static_cast<void*>(m_items + m_count++)) T(item);
    }
    void push_back(const T& item) { emplace_back(item); }
    void pop_back() { --m_count; }
    // The items of another list, behind those there are.
    template <std::ranges::sized_range Range>
    void append_range(const Range& items)
    {
        const size_t count = m_count + std::ranges::size(items);
        reserve(count);
        std::ranges::uninitialized_copy(items, std::ranges::subrange(m_items + m_count, m_items + count));
        m_count = count;
    }

    void reserve(const size_t room)
    {
        if (room > m_room)
            grow(room);
    }
    // Added items are of the value T{}.
    void resize(const size_t count)
    {
        reserve(count);
        if (count > m_count)
            std::uninitialized_value_construct(m_items + m_count, m_items + count);
        m_count = count;
    }
    void clear() { m_count = 0; }
};
