// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "Service.h"

namespace Nav
{
State Service::state(const Ticket ticket) const
{
    if (ticket.slot >= m_slots.size() || m_slots[ticket.slot].generation != ticket.generation)
        return State::None;
    return m_slots[ticket.slot].state;
}

void Service::deliver(const u32 now)
{
    m_delivered.swap(m_open);
    for (const Ticket ticket : m_delivered)
    {
        // An answer may let another agent go, or make this one ask again.
        const State state = this->state(ticket);
        if (state != State::Queued && state != State::Running)
            continue;

        Slot& slot = m_slots[ticket.slot];
        Agent& agent = *slot.agent;
        const Outcome outcome = agent.m_outcome;
        if (outcome == Outcome::Open || outcome == Outcome::More)
        {
            m_open.push_back(ticket);
            if (outcome == Outcome::More)
            {
                slot.state = State::Running;
                m_workers.start(agent, slot.key);
            }
            continue;
        }

        slot.state = outcome == Outcome::Found ? State::Found : State::Failed;
        agent.count(outcome != Outcome::NoWay, now);
        agent.answer(outcome);
    }
    m_delivered.clear();
}

u32 Service::enter(Agent& agent)
{
    u32 slot;
    if (m_free.empty())
    {
        slot = u32(m_slots.size());
        m_slots.emplace_back();
    }
    else
    {
        slot = m_free.back();
        m_free.pop_back();
    }
    m_slots[slot].agent = &agent;
    return slot;
}

void Service::leave(const u32 slot)
{
    give_up(slot);
    const u32 generation = m_slots[slot].generation;
    m_slots[slot] = {.generation = generation};
    m_free.push_back(slot);
}

bool Service::ask(const u32 index, const void* key, const u32 now)
{
    const Slot& slot = m_slots[index];
    if (slot.failures >= slot.agent->m_patience.failures && s32(slot.retry_at - now) > 0)
        return false;
    open(index, key, Outcome::Open);
    return true;
}

void Service::open(const u32 index, const void* key, const Outcome so_far)
{
    Slot& slot = m_slots[index];
    Agent& agent = *slot.agent;
    // The worker of the question before may have been already, and works for the creature of that question.
    if (slot.state == State::Queued || slot.state == State::Running)
    {
        m_workers.stop(agent);
        std::erase(m_open, Ticket{index, slot.generation});
    }
    agent.m_outcome = so_far;
    m_workers.start(agent, key);
    slot.key = key;
    slot.state = so_far == Outcome::Open ? State::Queued : State::Running;
    ++slot.generation;
    m_open.push_back({index, slot.generation});
}

void Service::give_up(const u32 index)
{
    Slot& slot = m_slots[index];
    if (slot.state == State::Queued || slot.state == State::Running)
    {
        m_workers.stop(*slot.agent);
        std::erase(m_open, Ticket{index, slot.generation});
    }
    ++slot.generation;
    slot.state = State::None;
}

Agent::Agent(Service& service, const Patience& patience) : m_service(service), m_slot(service.enter(*this)), m_patience(patience) {}

Agent::~Agent() { m_service.leave(m_slot); }

bool Agent::waits() const
{
    const State state = m_service.m_slots[m_slot].state;
    return state == State::Queued || state == State::Running;
}

bool Agent::is_under_way() const { return m_service.m_slots[m_slot].state == State::Running; }

void Agent::forget_failures()
{
    if (m_patience.of_the_question)
        m_service.m_slots[m_slot].failures = 0;
}

void Agent::count(const bool found, const u32 now)
{
    Service::Slot& slot = m_service.m_slots[m_slot];
    slot.failures = found ? 0 : slot.failures + 1;
    if (slot.failures >= m_patience.failures)
        slot.retry_at = now + m_patience.rest;
}
} // namespace Nav
