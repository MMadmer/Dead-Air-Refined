// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Lane.h"

#include "xrCore/Hitches.h"
#include "xrCore/Threading/TaskManager.hpp"

#include <algorithm>

namespace Assets
{
bool Lane::Entry::operator<(const Entry& other) const
{
    if (order.priority != other.order.priority)
        return order.priority > other.order.priority;
    if (order.need != other.order.need)
        return order.need < other.order.need;
    return turn > other.turn;
}

Lane::~Lane() { stop(); }

void Lane::start(u32 loaders)
{
    const Guard guard(m_lock);
    m_most = loaders;
    send();
}

void Lane::stop()
{
    xr_vector<TaskHandle> last;
    {
        const Guard guard(m_lock);
        m_most = 0;
        last.swap(m_loaders);
    }
    for (const TaskHandle loader : last)
        TaskScheduler->Wait(loader);
    drop_where([](const Slot&) { return true; });
    while (!pump(0))
        ;
}

void Lane::all_at_work(bool all)
{
    const Guard guard(m_lock);
    const u32 allowed = all ? u32(-1) : IN_PLAY;
    if (m_allowed == allowed)
        return;
    m_allowed = allowed;
    send();
}

Lane::Pause::Pause(Lane& lane) : m_lane(lane)
{
    Guard guard(m_lane.m_lock);
    ++m_lane.m_pauses;
    m_lane.m_come.wait(guard, [this] { return !m_lane.m_loading; });
}

Lane::Pause::~Pause()
{
    const Guard guard(m_lane.m_lock);
    --m_lane.m_pauses;
    m_lane.send();
}

bool Lane::may_begin()
{
    const u32 most = std::min(m_allowed, m_most);
    if (m_pauses || m_loading >= most || !any(m_queued))
        return false;
    return m_queued.front().order.priority != Priority::Prefetch || m_spare < std::max(1u, most - 1);
}

void Lane::send()
{
    if (!may_begin())
        return;
    const bool spare = m_queued.front().order.priority == Priority::Prefetch;
    if (std::exchange(m_sent[spare], true))
        return;
    std::erase_if(m_loaders, [](const TaskHandle loader) { return TaskScheduler->IsFinished(loader); });
    m_loaders.push_back(TaskScheduler->AddJob(
        spare ? JobPriority::Normal : JobPriority::High, "loader", [this, spare] { run(spare); }));
}

void Lane::run(bool spare)
{
    Guard guard(m_lock);
    m_sent[spare] = false;
    // What it was sent for may be gone, or something more urgent has come, which has a loader of its own.
    if (may_begin() && spare == (m_queued.front().order.priority == Priority::Prefetch))
    {
        const u32 place = take(m_queued);
        ++m_loading;
        m_spare += spare;
        send();
        load(place, guard);
        m_spare -= spare;
        --m_loading;
        m_come.notify_all();
    }
    send();
}

Lane::Slot* Lane::slot_of(Ticket ticket)
{
    if (!ticket || ticket.place >= m_slots.size() || m_slots[ticket.place].generation != ticket.generation)
        return nullptr;
    return &m_slots[ticket.place];
}

void Lane::enqueue(Heap& heap, u32 place, State state)
{
    Slot& slot = m_slots[place];
    slot.state = state;
    heap.push_back({slot.order, ++m_turn, place, ++slot.stamp});
    std::push_heap(heap.begin(), heap.end());
}

bool Lane::any(Heap& heap)
{
    while (!heap.empty() && m_slots[heap.front().place].stamp != heap.front().stamp)
    {
        std::pop_heap(heap.begin(), heap.end());
        heap.pop_back();
    }
    return !heap.empty();
}

u32 Lane::take(Heap& heap)
{
    const u32 place = heap.front().place;
    std::pop_heap(heap.begin(), heap.end());
    heap.pop_back();
    return place;
}

void Lane::load(u32 place, Guard& guard)
{
    Slot& slot = m_slots[place];
    slot.state = State::Loading;
    ++slot.stamp;
    Work* const work = slot.work.get();
    guard.unlock();
    work->load();
    guard.lock();
    enqueue(m_loaded, place, State::Loaded);
}

bool Lane::finish(u32 place, Guard& guard, const std::chrono::steady_clock::time_point* until)
{
    m_slots[place].state = State::Finishing;
    ++m_slots[place].stamp;
    Work* const work = m_slots[place].work.get();
    while (!m_slots[place].dropped)
    {
        guard.unlock();
        const bool last = work->finish();
        const bool late = until && std::chrono::steady_clock::now() >= *until;
        guard.lock();
        if (last)
            break;
        if (late)
        {
            enqueue(m_loaded, place, State::Loaded);
            return false;
        }
    }
    {
        const std::unique_ptr<Work> finished = vacate(place);
        guard.unlock();
    }
    guard.lock();
    return true;
}

void Lane::wait_for(u32 place, Guard& guard)
{
    const Hitches::Wait wait(Hitches::For::Loads);
    m_come.wait(guard, [this, place] { return m_slots[place].state != State::Loading; });
}

std::unique_ptr<Work> Lane::vacate(u32 place)
{
    Slot& slot = m_slots[place];
    slot.state = State::Free;
    slot.dropped = false;
    ++slot.stamp;
    if (!++slot.generation)
        ++slot.generation;
    m_free.push_back(place);
    return std::move(slot.work);
}

Ticket Lane::add(std::unique_ptr<Work> work, const Order& order)
{
    Ticket ticket;
    const Guard guard(m_lock);
    if (m_free.empty())
    {
        ticket.place = u32(m_slots.size());
        m_slots.emplace_back().generation = 1;
    }
    else
    {
        ticket.place = m_free.back();
        m_free.pop_back();
    }
    Slot& slot = m_slots[ticket.place];
    ticket.generation = slot.generation;
    slot.work = std::move(work);
    slot.order = order;
    enqueue(m_queued, ticket.place, State::Queued);
    send();
    return ticket;
}

bool Lane::raise(Ticket ticket, const Order& order)
{
    const Guard guard(m_lock);
    Slot* const slot = slot_of(ticket);
    if (!slot || slot->dropped)
        return false;
    Order& now = slot->order;
    if (order.owner)
        now.owner = order.owner;
    if (order.priority > now.priority || (order.priority == now.priority && order.need <= now.need))
        return true;
    now.priority = order.priority;
    now.need = order.need;
    if (slot->state == State::Queued)
    {
        enqueue(m_queued, ticket.place, State::Queued);
        send();
    }
    else if (slot->state == State::Loaded)
        enqueue(m_loaded, ticket.place, State::Loaded);
    return true;
}

bool Lane::pending(Ticket ticket) const
{
    const Guard guard(m_lock);
    const Slot* const slot = const_cast<Lane*>(this)->slot_of(ticket);
    return slot && !slot->dropped;
}

template <typename Which>
void Lane::drop_where(Which&& which)
{
    xr_vector<std::unique_ptr<Work>> gone;
    const Guard guard(m_lock);
    for (u32 place = 0; place < m_slots.size(); ++place)
    {
        Slot& slot = m_slots[place];
        if (slot.state == State::Free || !which(slot))
            continue;
        if (slot.state == State::Queued)
            gone.push_back(vacate(place));
        else
            slot.dropped = true;
    }
}

void Lane::drop(Ticket ticket)
{
    std::unique_ptr<Work> gone;
    const Guard guard(m_lock);
    Slot* const slot = slot_of(ticket);
    if (!slot)
        return;
    if (slot->state == State::Queued)
        gone = vacate(ticket.place);
    else
        slot->dropped = true;
}

void Lane::drop_of(const void* owner)
{
    drop_where([owner](const Slot& slot) { return slot.order.owner == owner; });
}

void Lane::drop_level()
{
    drop_where([](const Slot& slot) { return slot.order.of_level; });
}

void Lane::finish_now(Ticket ticket)
{
    Guard guard(m_lock);
    const Slot* const slot = slot_of(ticket);
    if (!slot)
        return;
    if (slot->state == State::Queued)
        load(ticket.place, guard);
    else if (slot->state == State::Loading)
        wait_for(ticket.place, guard);
    if (m_slots[ticket.place].state == State::Loaded)
        finish(ticket.place, guard, nullptr);
}

void Lane::finish_all_of(const void* owner, bool wait)
{
    Guard guard(m_lock);
    for (;;)
    {
        // What no loader has begun is loaded here first, so that the wait is for what they hold alone.
        constexpr u32 NONE = u32(-1);
        u32 queued = NONE, loaded = NONE, loading = NONE;
        for (u32 place = 0; place < m_slots.size(); ++place)
        {
            const Slot& slot = m_slots[place];
            if (slot.order.owner != owner || slot.state == State::Free)
                continue;
            if (slot.state == State::Queued &&
                (queued == NONE || slot.order.priority < m_slots[queued].order.priority))
            {
                queued = place;
            }
            else if (slot.state == State::Loaded)
                loaded = place;
            else if (slot.state == State::Loading)
                loading = place;
        }
        if (loaded != NONE)
            finish(loaded, guard, nullptr);
        else if (queued != NONE)
            load(queued, guard);
        else if (loading != NONE && wait)
            wait_for(loading, guard);
        else
            return;
    }
}

bool Lane::pump(u32 microseconds)
{
    const auto until = std::chrono::steady_clock::now() + std::chrono::microseconds(microseconds);
    Guard guard(m_lock);
    while (any(m_loaded))
    {
        if (!finish(take(m_loaded), guard, &until))
            return false;
        if (std::chrono::steady_clock::now() >= until)
            return !any(m_loaded);
    }
    return true;
}

Lane::Figures Lane::figures() const
{
    const Guard guard(m_lock);
    Figures figures{};
    for (const Slot& slot : m_slots)
    {
        figures.queued += slot.state == State::Queued;
        figures.loading += slot.state == State::Loading;
        figures.loaded += slot.state == State::Loaded || slot.state == State::Finishing;
    }
    return figures;
}

Lane& lane()
{
    static Lane the_lane;
    return the_lane;
}
} // namespace Assets
