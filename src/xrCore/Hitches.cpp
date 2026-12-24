// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Hitches.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>

int Hitches::slower_than_ms = 25;

namespace
{
using Hitches::For;
using Hitches::Work;

constexpr std::array<pcstr, size_t(Work::Count)> WORK_NAMES{"model", "motions", "texture", "sound", "particles", "pipeline",
    "script", "spawn", "destroy", "save", "file"};

constexpr u64 KEPT = 4096;
constexpr size_t NAME_WORDS = 9;
constexpr size_t NAME_LENGTH = NAME_WORDS * sizeof(u64);
constexpr u32 LINES_KEPT = 50;

struct Entry
{
    char name[NAME_LENGTH];
    s64 own;
    s64 whole;
    u32 frame;
    u16 thread;
    Work work;
    bool in_play;
};
constexpr size_t ENTRY_WORDS = sizeof(Entry) / sizeof(u64);
static_assert(sizeof(Entry) == ENTRY_WORDS * sizeof(u64) && std::is_trivially_copyable_v<Entry>);

// A slot says whose it is before and after its words are read, so an entry being overwritten is known as such.
struct Slot
{
    std::atomic<u64> stamp;
    std::array<std::atomic<u64>, ENTRY_WORDS> words;
};

struct Sum
{
    std::atomic<u64> count;
    std::atomic<s64> own;
    std::atomic<s64> longest;
};

enum Where
{
    Held,
    Beside,
    Loading,
    WHERE_COUNT
};

Slot s_ring[KEPT];
std::atomic<u64> s_head;
Sum s_sums[WHERE_COUNT][size_t(Work::Count)];

std::atomic<u16> s_threads;
std::atomic<u16> s_game_thread{u16(-1)};
std::atomic<u32> s_frame;
std::atomic<bool> s_in_play;

// The game thread's.
struct Frame
{
    s64 began;
    u64 first;
    s64 waited[size_t(For::Count)];
    float usual_ms;
} s_now;

struct Lines
{
    string1024 text[LINES_KEPT];
    u32 count;
} s_lines;

thread_local Hitches::Span* t_span;
thread_local u32 t_scopes;
thread_local const u16 t_thread = s_threads.fetch_add(1, std::memory_order_relaxed);

s64 now()
{
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

float ms(s64 ns) { return float(double(ns) * 1e-6); }

void write(const Entry& entry)
{
    const u64 index = s_head.fetch_add(1, std::memory_order_relaxed);
    Slot& slot = s_ring[index % KEPT];
    u64 words[ENTRY_WORDS];
    memcpy(words, &entry, sizeof(entry));
    slot.stamp.store(index * 2 + 1, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_release);
    for (size_t i = 0; i < ENTRY_WORDS; ++i)
        slot.words[i].store(words[i], std::memory_order_relaxed);
    slot.stamp.store(index * 2 + 2, std::memory_order_release);
}

bool read(u64 index, Entry& entry)
{
    const Slot& slot = s_ring[index % KEPT];
    if (slot.stamp.load(std::memory_order_acquire) != index * 2 + 2)
        return false;
    u64 words[ENTRY_WORDS];
    for (size_t i = 0; i < ENTRY_WORDS; ++i)
        words[i] = slot.words[i].load(std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_acquire);
    if (slot.stamp.load(std::memory_order_relaxed) != index * 2 + 2)
        return false;
    memcpy(&entry, words, sizeof(entry));
    return true;
}

// The longest entries that `wanted` takes, of those written since `first`, and what the others add up to.
template <u32 Count>
struct Longest
{
    Entry entries[Count];
    u32 taken{};
    u32 others{};
    s64 others_own{};
    s64 own{};

    template <typename Wanted>
    Longest(u64 first, Wanted&& wanted)
    {
        const u64 head = s_head.load(std::memory_order_acquire);
        Entry entry;
        for (u64 index = std::max(first, head > KEPT ? head - KEPT : 0); index < head; ++index)
        {
            if (!read(index, entry) || !wanted(entry))
                continue;
            own += entry.own;
            u32 place = taken;
            while (place && entries[place - 1].own < entry.own)
                --place;
            if (taken == Count)
            {
                const s64 left = place < Count ? entries[Count - 1].own : entry.own;
                others_own += left;
                ++others;
                if (place == Count)
                    continue;
                --taken;
            }
            std::copy_backward(entries + place, entries + taken, entries + taken + 1);
            entries[place] = entry;
            ++taken;
        }
    }
};

template <size_t Size>
struct Text
{
    char (&to)[Size];
    size_t length{};

    void operator()(pcstr format, ...)
    {
        va_list arguments;
        va_start(arguments, format);
        const int added = vsnprintf(to + length, Size - length, format, arguments);
        va_end(arguments);
        if (added > 0)
            length = std::min(length + size_t(added), Size - 1);
    }
};
} // namespace

void Hitches::Span::begin()
{
    m_outer = t_span;
    t_span = this;
    m_start = now();
}

s64 Hitches::Span::end(s64& whole)
{
    whole = now() - m_start;
    t_span = m_outer;
    if (m_outer)
        m_outer->m_inner += whole;
    return whole - m_inner;
}

Hitches::Scope::Scope(Work work, pcstr name)
    : m_name(name), m_work(work), m_counts(work != Work::File || !t_scopes), m_zone(WORK_NAMES[size_t(work)], name)
{
    if (!m_counts)
        return;
    ++t_scopes;
    begin();
}

Hitches::Scope::~Scope()
{
    if (!m_counts)
        return;
    --t_scopes;

    Entry entry;
    entry.own = end(entry.whole);
    // Of a long name the end says more: it is a path as a rule.
    const size_t length = m_name ? xr_strlen(m_name) : 0;
    const size_t kept = std::min(length, NAME_LENGTH - 1);
    memset(entry.name, 0, sizeof(entry.name));
    if (kept)
        memcpy(entry.name, m_name + length - kept, kept);
    entry.frame = s_frame.load(std::memory_order_relaxed);
    entry.thread = t_thread;
    entry.work = m_work;
    entry.in_play = s_in_play.load(std::memory_order_relaxed);
    write(entry);

    const bool held = entry.thread == s_game_thread.load(std::memory_order_relaxed);
    Sum& sum = s_sums[!entry.in_play ? Loading : held ? Held : Beside][size_t(m_work)];
    sum.count.fetch_add(1, std::memory_order_relaxed);
    sum.own.fetch_add(entry.own, std::memory_order_relaxed);
    s64 longest = sum.longest.load(std::memory_order_relaxed);
    while (longest < entry.own && !sum.longest.compare_exchange_weak(longest, entry.own, std::memory_order_relaxed))
        ;
}

Hitches::Wait::Wait(For what) : m_what(what), m_zone(what == For::Tasks ? "waits for tasks" : "waits for the graphics")
{
    begin();
}

Hitches::Wait::~Wait()
{
    s64 whole;
    const s64 own = end(whole);
    if (t_thread == s_game_thread.load(std::memory_order_relaxed))
        s_now.waited[size_t(m_what)] += own;
}

void Hitches::frame_begins(u32 frame)
{
    s_game_thread.store(t_thread, std::memory_order_relaxed);
    s_frame.store(frame, std::memory_order_relaxed);
    s_now.first = s_head.load(std::memory_order_relaxed);
    std::fill(std::begin(s_now.waited), std::end(s_now.waited), 0);
    s_now.began = now();
}

s64 Hitches::waited(For what) { return s_now.waited[size_t(what)]; }

pcstr Hitches::frame_ends(bool in_play)
{
    const s64 took = now() - s_now.began;
    const float took_ms = ms(took);
    const bool was_in_play = s_in_play.exchange(in_play, std::memory_order_relaxed);
    if (!in_play || !was_in_play)
    {
        s_now.usual_ms = 0.f;
        return nullptr;
    }

    const float usual_ms = s_now.usual_ms ? s_now.usual_ms : took_ms;
    s_now.usual_ms = usual_ms + (std::min(took_ms, usual_ms * 4.f) - usual_ms) / 32.f;
    if (!slower_than_ms || took_ms < float(slower_than_ms) || took_ms < usual_ms * 2.f)
        return nullptr;

    string1024& line = s_lines.text[s_lines.count++ % LINES_KEPT];
    Text<sizeof(line)> add{line};
    add("frame %u took %.1f ms, usually %.1f:", s_frame.load(std::memory_order_relaxed), took_ms, usual_ms);

    const Longest<6> held(s_now.first, [](const Entry& entry) { return entry.thread == t_thread; });
    for (u32 i = 0; i < held.taken; ++i)
        add(" %s %s %.1f,", WORK_NAMES[size_t(held.entries[i].work)], held.entries[i].name, ms(held.entries[i].own));
    if (held.others)
        add(" %u more %.1f,", held.others, ms(held.others_own));

    const s64 for_tasks = s_now.waited[size_t(For::Tasks)];
    const s64 for_loads = s_now.waited[size_t(For::Loads)];
    const s64 for_graphics = s_now.waited[size_t(For::Graphics)];
    add(" tasks waited for %.1f, loads %.1f, the graphics %.1f, not named %.1f", ms(for_tasks), ms(for_loads), ms(for_graphics),
        ms(std::max<s64>(took - held.own - for_tasks - for_loads - for_graphics, 0)));

    // What the other threads were busy with is the cause where they were waited for.
    if ((for_tasks + for_loads) * 4 > took)
    {
        const Longest<3> beside(s_now.first, [](const Entry& entry) { return entry.thread != t_thread; });
        for (u32 i = 0; i < beside.taken; ++i)
            add("%s %s %s %.1f", i ? "," : "; other threads:", WORK_NAMES[size_t(beside.entries[i].work)],
                beside.entries[i].name, ms(beside.entries[i].own));
    }
    return line;
}

void Hitches::report()
{
    static constexpr pcstr where_names[WHERE_COUNT]{"the game thread in play", "other threads in play", "while not in play"};
    for (u32 where = 0; where < WHERE_COUNT; ++where)
    {
        Msg("* [hitches] %s:", where_names[where]);
        for (size_t work = 0; work < size_t(Work::Count); ++work)
        {
            const Sum& sum = s_sums[where][work];
            if (const u64 count = sum.count.load(std::memory_order_relaxed))
                Msg("    %-10s %6llu, %9.1f ms, the longest %.1f ms", WORK_NAMES[work], count,
                    ms(sum.own.load(std::memory_order_relaxed)), ms(sum.longest.load(std::memory_order_relaxed)));
        }
    }

    const Longest<20> held(0, [game = s_game_thread.load(std::memory_order_relaxed)](const Entry& entry) {
        return entry.in_play && entry.thread == game;
    });
    if (held.taken)
        Msg("* [hitches] the longest on the game thread in play:");
    for (u32 i = 0; i < held.taken; ++i)
    {
        const Entry& entry = held.entries[i];
        Msg("    %-10s %6.1f ms, %.1f with what lay within, frame %u: %s", WORK_NAMES[size_t(entry.work)], ms(entry.own),
            ms(entry.whole), entry.frame, entry.name);
    }

    const u32 told = std::min(s_lines.count, LINES_KEPT);
    Msg("* [hitches] %u slow frames%s", s_lines.count, s_lines.count > told ? ", the last of them:" : told ? ":" : "");
    for (u32 i = s_lines.count - told; i < s_lines.count; ++i)
        Msg("    %s", s_lines.text[i % LINES_KEPT]);
}

void Hitches::reset()
{
    for (auto& sums : s_sums)
        for (Sum& sum : sums)
        {
            sum.count.store(0, std::memory_order_relaxed);
            sum.own.store(0, std::memory_order_relaxed);
            sum.longest.store(0, std::memory_order_relaxed);
        }
    for (Slot& slot : s_ring)
        slot.stamp.store(0, std::memory_order_relaxed);
    s_lines.count = 0;
}
