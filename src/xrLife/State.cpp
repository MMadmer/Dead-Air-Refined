// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "Systems.h"

namespace life
{
// ---- finders --------------------------------------------------------------------------------------------------------

namespace
{
Index row_with(const xr_vector<std::pair<u32, Index>>& sorted, const u32 key)
{
    const auto it = std::ranges::lower_bound(sorted, key, {}, &std::pair<u32, Index>::first);
    return it != sorted.end() && it->first == key ? it->second : none;
}
} // namespace

Index State::person(const Serial serial) const
{
    const Index i = row_with(person_by_serial, serial);
    return i < people.size() && people[i].serial == serial && people[i].alive() ? i : none;
}

Index State::person_of(const u16 object) const
{
    const Index i = object < person_by_object.size() ? person_by_object[object] : none;
    return i < people.size() && people[i].object == object && people[i].alive() ? i : none;
}

Index State::company_keyed(const u32 key) const
{
    const Index i = row_with(company_by_key, key);
    return i < companies.size() && companies[i].key == key && companies[i].way != Way::Gone ? i : none;
}

Index State::company_of(const u16 object) const
{
    const Index i = object < company_by_object.size() ? company_by_object[object] : none;
    return i < companies.size() && companies[i].object == object && companies[i].way != Way::Gone ? i : none;
}

const Entry* State::entry(const u32 number) const
{
    const auto it = std::ranges::lower_bound(journal, number, {}, &Entry::number);
    return it != journal.end() && it->number == number ? &*it : nullptr;
}

u8 State::line(const Rules& rules, const Index place, const u32 column) const
{
    const size_t columns = rules.communities.size() + rules.families.size();
    const size_t at = size_t(place) * columns + column;
    return column < columns && at < lines.size() ? lines[at] : 0;
}

void State::index()
{
    person_by_object.assign(0x10000, none);
    company_by_object.assign(0x10000, none);
    person_by_serial.clear();
    company_by_key.clear();
    for (size_t i = 0; i < people.size(); ++i)
    {
        if (!people[i].alive())
            continue;
        if (people[i].object != 0xffff)
            person_by_object[people[i].object] = Index(i);
        person_by_serial.emplace_back(people[i].serial, Index(i));
    }
    for (size_t i = 0; i < companies.size(); ++i)
    {
        if (companies[i].way == Way::Gone)
            continue;
        if (companies[i].object != 0xffff)
            company_by_object[companies[i].object] = Index(i);
        company_by_key.emplace_back(companies[i].key, Index(i));
    }
    std::ranges::sort(person_by_serial);
    std::ranges::sort(company_by_key);
}

// ---- the clock of the Zone ------------------------------------------------------------------------------------------

s64 Clock::age(const s64 calendar) const
{
    const s64 now = D0 + (calendar - T0) / whole * speed + (calendar - T0) % whole * speed / whole;
    const s64 most = s64(ceiling) * day * 1000;
    return std::max<s64>(ceiling ? std::min(now, std::max(most, D0)) : now, 0);
}

void Clock::set_speed(const s64 calendar, const s32 now)
{
    D0 = age(calendar);
    T0 = calendar;
    speed = std::clamp(now, 0, g_bounds->fastest);
}

void Clock::set_ceiling(const s64 calendar, const s32 days)
{
    D0 = age(calendar);
    T0 = calendar;
    ceiling = std::max(days, 0);
}

void Clock::add(const s64 calendar, const s64 milliseconds)
{
    D0 = std::max<s64>(age(calendar) + milliseconds, 0);
    T0 = calendar;
}

// ---- what the parts of the core share -------------------------------------------------------------------------------

void Life::at(const Time time, const EventKind kind, const u32 who, const u8 generation, const u16 extra)
{
    s.events.push_back({std::max(time, s.now), who, kind, generation, extra});
    std::ranges::push_heap(s.events, [](const Event& a, const Event& b) { return b < a; });
}

Index Life::row_for_person()
{
    for (size_t i = 0; i < s.people.size(); ++i)
    {
        if (s.people[i].serial != nobody)
            continue;
        const u8 generation = s.people[i].generation;
        s.people[i] = {};
        s.people[i].generation = u8(generation + 1);
        s.pasts[i] = {};
        return Index(i);
    }
    if (s.people.size() >= Limits::people)
        return none;
    s.people.emplace_back();
    s.pasts.emplace_back();
    return Index(s.people.size() - 1);
}

Index Life::row_for_company()
{
    for (size_t i = 0; i < s.companies.size(); ++i)
    {
        if (s.companies[i].way != Way::Gone)
            continue;
        const u8 generation = s.companies[i].generation;
        s.companies[i] = {};
        s.companies[i].generation = u8(generation + 1);
        s.routes[i] = {};
        s.known[i] = {};
        return Index(i);
    }
    if (s.companies.size() >= Limits::companies)
        return none;
    s.companies.emplace_back();
    s.routes.emplace_back();
    s.known.emplace_back();
    return Index(s.companies.size() - 1);
}

void Life::entered_person(const Index person)
{
    const Person& p = s.people[person];
    if (p.object != 0xffff)
        s.person_by_object[p.object] = person;
    // (Serials only grow: a new one belongs at the end.)
    if (s.person_by_serial.empty() || s.person_by_serial.back().first < p.serial)
        s.person_by_serial.emplace_back(p.serial, person);
}

void Life::entered_company(const Index company)
{
    const Company& c = s.companies[company];
    if (c.object != 0xffff)
        s.company_by_object[c.object] = company;
    if (s.company_by_key.empty() || s.company_by_key.back().first < c.key)
        s.company_by_key.emplace_back(c.key, company);
}

Intent& Life::intend(intent::Any what)
{
    Intent& said = out.emplace_back();
    said.number = s.next_intent++;
    said.time = s.now;
    said.what = std::move(what);
    return said;
}

Intent& Life::intend(const Index company, intent::Any what)
{
    const Company& about = s.companies[company];
    Intent& said = intend(std::move(what));
    said.object = about.object;
    said.generation = about.generation;
    said.key = about.key;
    return said;
}

Intent& Life::intend_person(const Index person, intent::Any what)
{
    const Person& about = s.people[person];
    Intent& said = intend(std::move(what));
    said.object = about.object;
    said.generation = about.generation;
    said.serial = about.serial;
    return said;
}
} // namespace life
