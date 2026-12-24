// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What is kept for the account of a card that hangs or is lost: which of the engine's scopes the card passed, and which
// buffers were given back lately. Nothing here calls Vulkan (vk_diagnostics.cpp does).
#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>

namespace xraccount
{
// The engine's scopes on the card. The card writes a scope's number into memory the processor reads where the scope begins
// and where everything of it is done; that memory outlives the device.
class ScopeTrail
{
public:
    static constexpr std::uint32_t kScopes = 4096; // the last ones: several frames of them
    // A scope this deep in others has no marks: every mark is a command of the card, and the pass round it has them.
    static constexpr std::uint32_t kMarkedDepth = 4;
    static constexpr std::size_t kMarkBytes = std::size_t(kScopes) * 2 * sizeof(std::uint32_t);
    static constexpr std::size_t BeginPlace(std::uint32_t number) { return std::size_t(number % kScopes) * 8; }
    static constexpr std::size_t EndPlace(std::uint32_t number) { return BeginPlace(number) + 4; }

    // Scopes get numbers from now on. `marks` is kMarkBytes of zeros the card writes; it stays until Close.
    void Open(const void* marks)
    {
        m_scopes = std::make_unique<Scope[]>(kScopes);
        m_marks = static_cast<const volatile std::uint32_t*>(marks);
    }
    void Close() { m_marks = nullptr; }
    bool On() const { return m_marks; }

    // The number of a scope about to be recorded, on any thread; 0 when none is kept. The name lives as long as the
    // program.
    std::uint32_t Take(const char* name, std::uint32_t depth)
    {
        if (!m_marks || depth >= kMarkedDepth)
            return 0;
        const std::uint32_t number = m_last.fetch_add(1, std::memory_order_relaxed) + 1;
        Scope& scope = m_scopes[number % kScopes];
        scope.name.store(name, std::memory_order_relaxed);
        scope.depth.store(depth, std::memory_order_relaxed);
        scope.number.store(number, std::memory_order_release);
        return number;
    }

    // tell(name, depth) for every scope the card began and did not finish, in the order they were recorded. Returns the
    // last one it finished, null when there is none.
    template <class Tell>
    const char* Unfinished(Tell&& tell) const
    {
        const char* finished = nullptr;
        if (!m_marks)
            return finished;
        const std::uint32_t last = m_last.load(std::memory_order_acquire);
        for (std::uint32_t back = kScopes; back-- > 0;)
        {
            const std::uint32_t number = last - back;
            const Scope& scope = m_scopes[number % kScopes];
            if (!number || scope.number.load(std::memory_order_acquire) != number)
                continue;
            const char* name = scope.name.load(std::memory_order_relaxed);
            if (m_marks[EndPlace(number) / 4] == number)
                finished = name;
            else if (m_marks[BeginPlace(number) / 4] == number)
                tell(name, scope.depth.load(std::memory_order_relaxed));
        }
        return finished;
    }

private:
    struct Scope
    {
        std::atomic<const char*> name{nullptr};
        std::atomic<std::uint32_t> number{0}, depth{0};
    };
    std::unique_ptr<Scope[]> m_scopes;
    const volatile std::uint32_t* m_marks = nullptr;
    std::atomic<std::uint32_t> m_last{0};
};

// How [at, at + size) lies to an address known to `precision` bytes (a power of two; 0 counts as 1).
enum class Nearness
{
    Apart,
    Near, // the address may lie in it
    Holds
};

inline Nearness NearnessOf(std::uint64_t address, std::uint64_t precision, std::uint64_t at, std::uint64_t size)
{
    if (!size)
        return Nearness::Apart;
    if (address >= at && address - at < size)
        return Nearness::Holds;
    const std::uint64_t spread = precision ? precision - 1 : 0;
    const std::uint64_t low = address & ~spread, high = address | spread;
    return at <= high && at + (size - 1) >= low ? Nearness::Near : Nearness::Apart;
}

// The buffers given back last. The owner holds a lock around every call.
class GoneBuffers
{
public:
    static constexpr std::size_t kName = 48;
    struct Entry
    {
        std::uint64_t address = 0, size = 0, frame = 0;
        const void* creator = nullptr;
        char name[kName]{};
    };

    void Note(std::uint64_t address, std::uint64_t size, std::uint64_t frame, const void* creator, const char* name)
    {
        Entry& entry = m_entries[m_next++ % m_entries.size()];
        entry.address = address;
        entry.size = size;
        entry.frame = frame;
        entry.creator = creator;
        const std::size_t length = strnlen(name, kName - 1);
        std::memcpy(entry.name, name, length);
        entry.name[length] = 0;
    }

    // visit(entry), the newest first.
    template <class Visit>
    void Each(Visit&& visit) const
    {
        const std::size_t count = m_next < m_entries.size() ? m_next : m_entries.size();
        for (std::size_t back = 1; back <= count; ++back)
            visit(m_entries[(m_next - back) % m_entries.size()]);
    }

private:
    std::array<Entry, 512> m_entries;
    std::size_t m_next = 0;
};
} // namespace xraccount
