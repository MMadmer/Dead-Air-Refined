// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "item/HandsDirector.h"

#include <algorithm>

namespace hands
{
pcstr name_of(Owner owner)
{
    static constexpr pcstr names[]{
        "items", "script", "load", "ladder", "seat", "held scene",
        "pda", "scene", "beast", "parkour", "roll", "faint"};
    static_assert(std::size(names) == size_t(Owner::Count));
    return names[size_t(owner)];
}

u32 Director::ask(const Request& request)
{
    VERIFY(request.owner != Owner::Items && request.owner < Owner::Count);
    // Of all directors: a ticket of the last level means nothing to the one of this.
    static u32 last_ticket = 0;
    if (++last_ticket == 0)
        ++last_ticket;
    m_standing.push_back({request, last_ticket});
    ++m_revision;
    return last_ticket;
}

void Director::yield(u32 ticket)
{
    if (std::erase_if(m_standing, [ticket](const Standing& one) { return one.ticket == ticket; }))
        ++m_revision;
}

void Director::yield_all(Owner owner)
{
    std::erase_if(m_standing, [owner](const Standing& one) { return one.request.owner == owner; });
    ++m_revision;
}

void Director::open_slots(Owner owner, u16 slots)
{
    for (size_t i = m_standing.size(); i-- && slots;)
    {
        Request& request = m_standing[i].request;
        const u16 opened = request.slots & slots;
        if (request.owner != owner || !opened)
            continue;
        slots &= ~opened;
        request.slots &= ~opened;
        if (!request.slots)
            m_standing.erase(m_standing.begin() + i);
    }
    ++m_revision;
}

void Director::change(u32 ticket, Owner owner)
{
    VERIFY(owner != Owner::Items && owner < Owner::Count);
    const auto one = std::ranges::find(m_standing, ticket, &Standing::ticket);
    if (one == m_standing.end() || one->request.owner == owner)
        return;
    one->request.owner = owner;
    ++m_revision;
}

void Director::clear()
{
    m_standing.clear();
    ++m_revision;
}

void Director::settle()
{
    if (m_settled == m_revision)
        return;
    // What a guest changes in answer is settled the next time.
    const u32 revision = m_revision;
    while (tell_one(false))
        ;
    while (tell_one(true))
        ;
    m_settled = revision;
}

// The list may be another one after every word, so it is looked through anew.
bool Director::tell_one(bool given)
{
    for (Standing& one : m_standing)
    {
        if (!one.request.guest || one.told_given == given || has(one) != given)
            continue;
        one.told_given = given;
        Guest& guest = *one.request.guest;
        if (given)
            guest.hands_given();
        else
            guest.hands_taken();
        return true;
    }
    return false;
}

bool Director::has(u32 ticket) const
{
    const Standing* const one = find(ticket);
    return one && has(*one);
}

bool Director::has(const Standing& one) const
{
    for (const Hand hand : {Right, Left})
    {
        if ((one.request.hands & hand) && strongest(hand) != &one)
            return false;
    }
    return one.request.hands != None;
}

Owner Director::holder(Hand hand) const
{
    const Standing* const one = strongest(hand);
    return one ? one->request.owner : Owner::Items;
}

bool Director::is_shut(u16 slot) const
{
    return slot < 16 &&
        std::ranges::any_of(m_standing, [slot](const Standing& one) { return (one.request.slots >> slot & 1) != 0; });
}

bool Director::left_item_shut() const
{
    return std::ranges::any_of(m_standing, [](const Standing& one) { return one.request.left_item; });
}

bool Director::at_once() const
{
    return std::ranges::any_of(m_standing, [](const Standing& one) { return one.request.at_once; });
}

u32 Director::count(Owner owner) const
{
    return u32(std::ranges::count_if(m_standing, [owner](const Standing& one) { return one.request.owner == owner; }));
}

const Director::Standing* Director::find(u32 ticket) const
{
    const auto it = std::ranges::find(m_standing, ticket, &Standing::ticket);
    return it == m_standing.end() ? nullptr : &*it;
}

const Director::Standing* Director::strongest(Hand hand) const
{
    const Standing* best = nullptr;
    for (const Standing& one : m_standing)
    {
        if ((one.request.hands & hand) && (!best || one.request.owner >= best->request.owner))
            best = &one;
    }
    return best;
}
} // namespace hands
