// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "EventQueue.h"

#include <algorithm>
#include <bit>

namespace xray::devices
{
namespace
{
struct Pair
{
    float x, y;
};
static_assert(sizeof(Pair) == sizeof(u64));

// Where a stick or a trigger is stands for all the places it was in; the others are added up.
constexpr size_t LAST_ONE_COUNTS = 4;

constexpr Event::Kind KIND_OF_HEAP[]{ Event::Kind::MouseMove, Event::Kind::MouseWheel, Event::Kind::PadTouch, Event::Kind::PadTurn,
    Event::Kind::PadStick, Event::Kind::PadStick, Event::Kind::PadDepth, Event::Kind::PadDepth };

size_t heap_of(const Event& event)
{
    const auto first = size_t(std::ranges::find(KIND_OF_HEAP, event.kind) - std::begin(KIND_OF_HEAP));
    return first < LAST_ONE_COUNTS ? first : first + (event.code ? 1 : 0);
}
} // namespace

EventQueue::EventQueue() : m_ring(std::make_unique<Cell[]>(SIZE))
{
    static_assert(std::size(KIND_OF_HEAP) == HEAPS);
    for (u32 i = 0; i < SIZE; ++i)
        m_ring[i].turn.store(i, std::memory_order_relaxed);
}

EventQueue::~EventQueue()
{
    for (Late* late = m_late.load(); late;)
        xr_delete(std::exchange(late, late->next));
}

bool EventQueue::place(const Event& event)
{
    for (u64 at = m_end.load(std::memory_order_relaxed);;)
    {
        Cell& cell = m_ring[at % SIZE];
        const u64 turn = cell.turn.load(std::memory_order_acquire);
        if (turn < at)
            return false; // it still holds what was put a whole ring ago
        if (turn > at)
            at = m_end.load(std::memory_order_relaxed);
        else if (m_end.compare_exchange_weak(at, at + 1, std::memory_order_relaxed))
        {
            cell.event = event;
            cell.turn.store(at + 1, std::memory_order_release);
            return true;
        }
    }
}

void EventQueue::add_up(const Event& event)
{
    const size_t which = heap_of(event);
    Heap& heap = m_heaps[which];
    if (which < LAST_ONE_COUNTS)
    {
        u64 seen = heap.at.load(std::memory_order_relaxed);
        const auto with_this = [&event](const Pair before) { return std::bit_cast<u64>(Pair{ before.x + event.x, before.y + event.y }); };
        while (!heap.at.compare_exchange_weak(seen, with_this(std::bit_cast<Pair>(seen))))
        {
        }
    }
    else
        heap.at.store(std::bit_cast<u64>(Pair{ event.x, event.y }));
    heap.time.store(event.time);
    heap.device.store(event.device);
    heap.any.store(true);
    m_heaped.store(true);
}

template <typename Function>
void EventQueue::take_heaps(Function&& give)
{
    if (!m_heaped.exchange(false))
        return;
    for (size_t which = 0; which < HEAPS; ++which)
    {
        Heap& heap = m_heaps[which];
        if (!heap.any.exchange(false))
            continue;
        const bool sum = which < LAST_ONE_COUNTS;
        const Pair at = std::bit_cast<Pair>(sum ? heap.at.exchange(0) : heap.at.load());
        give(Event{ .time = heap.time.load(), .device = heap.device.load(), .kind = KIND_OF_HEAP[which],
            .down = KIND_OF_HEAP[which] == Event::Kind::PadDepth, .code = u32(sum ? 0 : which % 2), .x = at.x, .y = at.y });
    }
}

void EventQueue::put(const Event& event)
{
    if (is_motion(event.kind))
    {
        if (m_motions.fetch_add(1) < MOTIONS && place(event))
            return;
        m_motions.fetch_sub(1);
        add_up(event);
        return;
    }

    // What had moved before an act is heard before it.
    take_heaps([this](const Event& moved)
    {
        m_motions.fetch_add(1);
        if (place(moved))
            return;
        m_motions.fetch_sub(1);
        add_up(moved);
    });
    if (place(event))
        return;

    auto* const late = xr_new<Late>(event, m_late.load(std::memory_order_relaxed));
    while (!m_late.compare_exchange_weak(late->next, late, std::memory_order_release, std::memory_order_relaxed))
    {
    }
}

void EventQueue::take(xr_vector<Event>& events)
{
    for (;; ++m_begin)
    {
        Cell& cell = m_ring[m_begin % SIZE];
        if (cell.turn.load(std::memory_order_acquire) != m_begin + 1)
            break;
        events.push_back(cell.event);
        cell.turn.store(m_begin + SIZE, std::memory_order_release);
        if (is_motion(events.back().kind))
            m_motions.fetch_sub(1);
    }

    // They lie the last one first.
    const auto before = ptrdiff_t(events.size());
    for (Late* late = m_late.exchange(nullptr, std::memory_order_acquire); late;)
    {
        events.push_back(late->event);
        xr_delete(std::exchange(late, late->next));
    }
    std::reverse(events.begin() + before, events.end());

    take_heaps([&events](const Event& moved) { events.push_back(moved); });
    if (!std::ranges::is_sorted(events, {}, &Event::time))
        std::ranges::stable_sort(events, {}, &Event::time);
}
} // namespace xray::devices
