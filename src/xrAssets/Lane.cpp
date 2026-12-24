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

void Lane::start(u32 loaders, u32 makers)
{
    const Guard guard(m_lock);
    m_crews[Loaders].most = loaders;
    m_crews[Loaders].in_play = IN_PLAY;
    m_crews[Makers].most = makers;
    m_crews[Makers].in_play = std::max(1u, makers / MAKERS_IN_PLAY);
    send(Loaders);
    send(Makers);
}

void Lane::stop()
{
    xr_vector<TaskHandle> last;
    {
        const Guard guard(m_lock);
        for (Crew& crew : m_crews)
            crew.most = 0;
        last.swap(m_jobs);
    }
    for (const TaskHandle job : last)
        TaskScheduler->Wait(job);
    drop_where([](const Slot&) { return true; });
    while (!pump(0))
        ;
}

void Lane::all_at_work(bool all)
{
    const Guard guard(m_lock);
    if (std::exchange(m_all, all) == all)
        return;
    send(Loaders);
    send(Makers);
}

Lane::Pause::Pause(Lane& lane) : m_lane(lane)
{
    Guard guard(m_lane.m_lock);
    ++m_lane.m_pauses;
    m_lane.m_come.wait(guard, [this] { return !m_lane.m_crews[Loaders].at_work && !m_lane.m_crews[Makers].at_work; });
}

Lane::Pause::~Pause()
{
    const Guard guard(m_lane.m_lock);
    --m_lane.m_pauses;
    m_lane.send(Loaders);
    m_lane.send(Makers);
}

bool Lane::may_begin(Kind kind)
{
    Crew& crew = m_crews[kind];
    const u32 most = most_of(crew);
    if (m_pauses || crew.at_work >= most || !any(crew.queued))
        return false;
    return crew.queued.front().order.priority != Priority::Prefetch || m_spare < std::max(1u, most - 1);
}

void Lane::send(Kind kind)
{
    if (!may_begin(kind) || std::exchange(m_crews[kind].sent, true))
        return;
    std::erase_if(m_jobs, [](const TaskHandle job) { return TaskScheduler->IsFinished(job); });
    // Whatever is loaded may be waited for before it has come, so its thread gives way to nobody.
    m_jobs.push_back(kind == Loaders ?
            TaskScheduler->AddServiceJob(JobPriority::High, "loader", [this] { run(Loaders); }) :
            TaskScheduler->AddServiceJob(JobPriority::Low, "maker", [this] { run(Makers); }));
}

void Lane::run(Kind kind)
{
    Guard guard(m_lock);
    Crew& crew = m_crews[kind];
    crew.sent = false;
    // What it was sent for may be gone.
    if (may_begin(kind))
    {
        const bool spare = crew.queued.front().order.priority == Priority::Prefetch;
        const u32 place = take(crew.queued);
        ++crew.at_work;
        m_spare += spare;
        send(kind);
        load(place, guard);
        m_spare -= spare;
        --crew.at_work;
        m_come.notify_all();
    }
    send(kind);
}

Lane::Slot* Lane::slot_of(Ticket ticket)
{
    if (!ticket || ticket.place >= m_slots.size() || m_slots[ticket.place].generation != ticket.generation)
        return nullptr;
    return &m_slots[ticket.place];
}

const Lane::Slot* Lane::waiting(Ticket ticket)
{
    const Slot* const slot = slot_of(ticket);
    return slot && slot->state == State::Queued ? slot : nullptr;
}

void Lane::enqueue(Heap& heap, u32 place, State state)
{
    Slot& slot = m_slots[place];
    slot.state = state;
    heap.push_back({slot.order, slot.turn, place, ++slot.stamp});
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
    slot.turn = ++m_turn;
    enqueue(m_crews[kind_of(order)].queued, ticket.place, State::Queued);
    send(kind_of(order));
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
        enqueue(m_crews[kind_of(now)].queued, ticket.place, State::Queued);
        send(kind_of(now));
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

void Lane::read_ahead(Ticket ticket, ReadAhead::Wish wish)
{
    ReadAhead::Rank rank;
    {
        const Guard guard(m_lock);
        const Slot* const slot = waiting(ticket);
        if (!slot)
            return;
        rank = {u32(slot->order.priority), slot->order.need};
    }
    ReadAhead::add(rank, [this, ticket, wish = std::move(wish)](ReadAhead::Batch& batch) {
        {
            const Guard guard(m_lock);
            if (!waiting(ticket))
                return;
        }
        wish(batch);
    });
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
