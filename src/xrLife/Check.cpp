// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What must hold of a state between two steps. Nothing is put right here: a line names the row and what is wrong with
// it. No index is trusted, since a state that is broken is what this is for.

#include "stdafx.h"
#include "Systems.h"

#include <algorithm>
#include <functional>
#include <limits>

namespace life::checks
{
namespace
{
constexpr size_t most_lines = 1000;
constexpr u32 purse_most = 0x7fffffff;
constexpr Time answered_in = 3 * day; // whoever is to be born

template <typename... Values>
void say(Faults& faults, const pcstr format, const Values... values)
{
    if (faults.size() >= most_lines)
        return;
    string512 line;
    xr_sprintf(line, format, values...);
    faults.emplace_back(line);
}

// None, or a row of a table.
template <typename T>
bool fits(const T row, const size_t count)
{
    return row == std::numeric_limits<T>::max() || row < count;
}

template <class Rows, class Field>
bool ascending(const Rows& table, const Field field)
{
    return std::ranges::adjacent_find(table, std::ranges::greater_equal{}, field) == table.end();
}

template <class Rows, class Field>
bool differ(const Rows& table, const Field field)
{
    xr_vector<u32> keys;
    for (const auto& row : table)
        keys.push_back(std::invoke(field, row));
    std::ranges::sort(keys);
    return std::ranges::adjacent_find(keys) == keys.end();
}

class Checking
{
    const State& s;
    const Rules& r;
    const Map& m;
    Faults& m_faults;
    std::span<const u32> m_awaited; // births the game has not come to, or that wait until the player is gone
    xr_vector<bool> m_company_dated, m_person_dated; // an event of the present generation is on its way
    xr_vector<bool> m_fighting;                      // companies that stand in a fight

    [[nodiscard]] bool is_company(const Index row) const
    {
        return row < s.companies.size() && s.companies[row].way != Way::Gone;
    }
    [[nodiscard]] bool dated(const EventKind kind, const u32 who, const Time time) const
    {
        return std::ranges::any_of(s.events,
            [&](const Event& event) { return event.kind == kind && event.who == who && event.time == time; });
    }
    [[nodiscard]] bool dated(const EventKind kind, const u32 who) const
    {
        return std::ranges::any_of(
            s.events, [&](const Event& event) { return event.kind == kind && event.who == who; });
    }

    // The tables that go by a row of the data. Without them nothing else can be asked.
    [[nodiscard]] bool tables()
    {
        bool as_meant = true;
        const auto size = [&](const pcstr table, const size_t is, const size_t meant) {
            if (is == meant)
                return;
            as_meant = false;
            say(m_faults, "the table of %s has %zu rows instead of %zu", table, is, meant);
        };
        const size_t peoples = r.communities.size(), kinds = r.families.size();
        size("pasts", s.pasts.size(), s.people.size());
        size("routes", s.routes.size(), s.companies.size());
        size("what companies know", s.known.size(), s.companies.size());
        size("places", s.places.size(), m.places.size());
        size("birth lines", s.lines.size(), m.places.size() * (peoples + kinds));
        size("seats", s.seats.size(), m.seats.size());
        size("vertices", s.first_at.size(), m.vertices.size());
        size("regions", s.regions.size(), m.regions.size());
        size("beasts", s.accounts.size(), m.regions.size() * kinds);
        size("populations", s.populations.size(), peoples);
        size("campaigns", s.campaigns.size(), peoples);
        size("relations", s.relations.size(), peoples * peoples);
        size("hazards", s.hazards.size(), r.hazards.size());
        size("stories", s.stories_at.size(), r.stories.size());
        size("words", s.words_used.size(), r.remarks.size());
        size("the finder of people", s.person_by_object.size(), 0x10000);
        size("the finder of companies", s.company_by_object.size(), 0x10000);
        if (s.people.size() > Limits::people || s.companies.size() > Limits::companies)
            say(m_faults, "%zu people and %zu companies are too many", s.people.size(), s.companies.size());
        if (!s.text.empty() && (s.text.front() || s.text.back()))
            say(m_faults, "the pool of names does not begin and end with a 0");
        return as_meant;
    }

    // ---- events

    void events()
    {
        m_company_dated.resize(s.companies.size());
        m_person_dated.resize(s.people.size());
        if (!std::ranges::is_heap(s.events, [](const Event& a, const Event& b) { return b < a; }))
            say(m_faults, "the events are no heap");
        for (const Event& event : s.events)
        {
            if (event.time < s.now)
                say(m_faults, "event %u of %u is %u seconds late", u32(event.kind), event.who, s.now - event.time);
            size_t count = ~size_t(0);
            switch (event.kind)
            {
            case EventKind::Leg:
            case EventKind::Stay:
                count = s.companies.size();
                if (event.who < count && s.companies[event.who].way != Way::Gone &&
                    s.companies[event.who].generation == event.generation)
                    m_company_dated[event.who] = true;
                break;
            case EventKind::Occupation:
                count = s.people.size();
                if (event.who < count && s.people[event.who].alive() &&
                    s.people[event.who].generation == event.generation)
                    m_person_dated[event.who] = true;
                break;
            case EventKind::Council:
            case EventKind::Campaign:
            case EventKind::Arrivals: count = r.communities.size(); break;
            case EventKind::Region: count = m.regions.size(); break;
            case EventKind::Stock: count = s.stores.size(); break;
            case EventKind::Succession: count = s.vacancies.size(); break;
            case EventKind::Hazard: count = r.hazards.size(); break;
            case EventKind::HazardAt:
                count = r.hazards.size();
                if (event.extra >= m.levels.size())
                    say(m_faults, "hazard %u is to reach level %u, which there is not", event.who, u32(event.extra));
                break;
            default: break;
            }
            if (event.who >= count)
                say(m_faults, "event %u is of row %u, which there is not", u32(event.kind), event.who);
        }
        if (s.generation)
            days();
    }

    // What has a day of its own has it once.
    void days()
    {
        const auto daily = [&](const EventKind kind, const pcstr whose, const size_t count, const auto& has_any) {
            xr_vector<u32> on_the_way(count);
            for (const Event& event : s.events)
                if (event.kind == kind && event.who < count)
                    ++on_the_way[event.who];
            for (size_t i = 0; i < count; ++i)
                if (on_the_way[i] != 1 && has_any(i))
                    say(m_faults, "the day of %s %zu is dated %u times", whose, i, on_the_way[i]);
        };
        const auto every = [](size_t) { return true; };
        daily(EventKind::Arrivals, "community", r.communities.size(), every);
        daily(EventKind::Council, "the council of community", r.communities.size(),
            [&](const size_t i) { return r.communities[i].council != Council::None; });
        daily(EventKind::Region, "region", m.regions.size(), every);
        daily(EventKind::Stock, "store", s.stores.size(), every);
        daily(EventKind::Journal, "the journal", 1, every);
    }

    // ---- people

    void people()
    {
        for (size_t i = 0; i < s.people.size(); ++i)
        {
            const Person& p = s.people[i];
            if (p.alive())
                person(Index(i));
            else if (p.serial != nobody || p.company != none || p.next != none)
                say(m_faults, "row %zu of the people is free and still speaks of person %u", i, p.serial);
        }
        if (!ascending(s.person_by_serial, &std::pair<u32, Index>::first))
            say(m_faults, "the finder of people is not in order");
    }

    void person(const Index row)
    {
        const Person& p = s.people[row];
        const Past& past = s.pasts[row];
        if (p.serial <= the_player || p.serial >= s.next_serial)
            say(m_faults, "person %u has a serial that was not given yet", p.serial);
        if (s.person(p.serial) != row)
            say(m_faults, "person %u: the finder by serial leads elsewhere", p.serial);
        if (p.object != 0xffff && s.person_of(p.object) != row)
            say(m_faults, "person %u: the finder by object %u leads elsewhere", p.serial, u32(p.object));

        const auto within = [&](const pcstr what, const bool is) {
            if (!is)
                say(m_faults, "person %u: his %s lies outside its table", p.serial, what);
        };
        within("community", fits(p.community, r.communities.size()));
        within("calling", fits(p.calling, r.callings.size()));
        within("activity", fits(p.activity, r.activities.size()));
        within("home", fits(p.home, m.places.size()));
        within("company", p.company == none || is_company(p.company));
        within("seat", fits(p.seat, m.seats.size()));
        within("step", p.step < Limits::steps);
        within("origin", fits(past.origin, r.origins.size()));
        within("dream", fits(past.dream, r.dreams.size()));
        within("source", fits(past.came_by, m.places.size()));
        within("first home", fits(past.left_home, m.places.size()));
        within("name", (!past.name || past.name < s.text.size()) && (!past.profile || past.profile < s.text.size()));
        within("successor", !past.successor || past.successor < s.text.size());
        if (std::ranges::any_of(past.memories, [&](const Memory& of) { return of.entry >= s.next_entry; }))
            say(m_faults, "person %u remembers what is not written yet", p.serial);
        if (p.purse > purse_most)
            say(m_faults, "person %u: his purse of %u is less than nothing", p.serial, p.purse);

        if (p.until > s.now && !m_person_dated[row])
            say(m_faults, "person %u: nothing ends what he does", p.serial);
        if (is_company(p.company))
        {
            // Whatever he is at once ended while he was with nobody; no event will ever come for him.
            const Company& c = s.companies[p.company];
            if (c.way == Way::Stays && c.place != none && !(c.flags & Flags::Player) && p.activity != none8 &&
                p.until <= s.now)
                say(m_faults, "person %u is still at what ended %u seconds ago", p.serial, s.now - p.until);
        }
        seat(p);
    }

    void seat(const Person& p)
    {
        if (p.seat >= m.seats.size())
            return;
        if (s.seats[p.seat] != p.serial)
            say(m_faults, "person %u: seat %u is that of person %u", p.serial, p.seat, s.seats[p.seat]);
        const Index place = m.seats[p.seat].place;
        if (!is_company(p.company) || s.companies[p.company].way != Way::Stays)
            say(m_faults, "person %u: has seat %u and is on the way", p.serial, p.seat);
        else if (s.companies[p.company].place != place)
            say(m_faults, "person %u: seat %u is not where his company stays", p.serial, p.seat);
    }

    void seats()
    {
        for (size_t i = 0; i < s.seats.size(); ++i)
            if (s.seats[i] != nobody)
                if (const Index holder = s.person(s.seats[i]); holder == none || s.people[holder].seat != i)
                    say(m_faults, "seat %zu is held for person %u, who does not know", i, s.seats[i]);
    }

    // ---- companies

    void companies()
    {
        for (size_t i = 0; i < s.companies.size(); ++i)
        {
            const Company& c = s.companies[i];
            if (c.way != Way::Gone)
                company(Index(i));
            else if (c.key || c.first != none || c.count)
                say(m_faults, "row %zu of the companies is free and still speaks of company %u", i, c.key);
        }
        if (!ascending(s.company_by_key, &std::pair<u32, Index>::first))
            say(m_faults, "the finder of companies is not in order");
        members();
        lists();
    }

    void company(const Index row)
    {
        const Company& c = s.companies[row];
        if (!c.key || c.key >= s.next_company)
            say(m_faults, "company %u has a key that was not given yet", c.key);
        if (s.company_keyed(c.key) != row)
            say(m_faults, "company %u: the finder by key leads elsewhere", c.key);
        if (c.object != 0xffff && s.company_of(c.object) != row)
            say(m_faults, "company %u: the finder by object %u leads elsewhere", c.key, u32(c.object));

        const auto within = [&](const pcstr what, const bool is) {
            if (!is)
                say(m_faults, "company %u: its %s lies outside its table", c.key, what);
        };
        within("community", fits(c.community, r.communities.size()));
        within("family", fits(c.family, r.families.size()));
        within("kind", fits(c.kind, r.squads.size()));
        within("home", fits(c.home, m.places.size()));
        within("place", fits(c.place, m.places.size()));
        within("goal", fits(c.goal, m.places.size()));
        within("last place", fits(c.came_from, m.places.size()));
        within("vertex", fits(c.vertex, m.vertices.size()));
        within("next vertex", fits(c.to, m.vertices.size()));
        within("outing", fits(c.outing, r.outings.size()));
        within("hazard", fits(c.hazard, r.hazards.size()));
        within("step", c.step < Limits::steps);
        within("load", !c.loads || (c.loads >> 24) < r.goods.size());
        within("companion", c.with == none || (is_company(c.with) && c.with != row));
        const Route& route = s.routes[row];
        within("way", route.count <= Route::most && route.at <= route.count &&
            std::all_of(route.points, route.points + std::min<u32>(route.count, Route::most),
                [&](const Index point) { return point < m.vertices.size(); }));
        if (std::ranges::any_of(s.known[row].entries, [&](const u32 entry) { return entry >= s.next_entry; }))
            say(m_faults, "company %u knows what is not written yet", c.key);
        if (c.community != none8 && c.family != none8)
            say(m_faults, "company %u is of people and of beasts", c.key);

        if (c.way == Way::Walks && c.place != none)
            say(m_faults, "company %u is on the way and at place %u", c.key, u32(c.place));
        else if (c.way != Way::Walks && c.place < m.places.size() && c.vertex != m.places[c.place].vertex)
            say(m_faults, "company %u is not where its place %u lies", c.key, u32(c.place));

        if (c.way == Way::Fights)
        {
            if (!m_fighting[row])
                say(m_faults, "company %u fights in no fight", c.key);
            return;
        }
        // Who is led by a script, by the player or by another company waits for that one.
        const bool by_itself = !(c.flags & (Flags::Held | Flags::Player | Flags::Led));
        if (by_itself && (c.way == Way::Walks || c.until != never) && !m_company_dated[row])
            say(m_faults, "company %u: nothing will ask it what comes next", c.key);
    }

    void members()
    {
        xr_vector<bool> linked(s.people.size());
        for (size_t i = 0; i < s.companies.size(); ++i)
        {
            const Company& c = s.companies[i];
            if (c.way == Way::Gone)
                continue;
            if (c.family != none8)
            {
                if (c.first != none)
                    say(m_faults, "company %u is of beasts and has people", c.key);
                continue;
            }
            u32 count = 0, leaders = 0;
            for (Index row = c.first; row != none; row = s.people[row].next)
            {
                if (row >= s.people.size() || linked[row])
                {
                    say(m_faults, "company %u: the list of its people does not end, row %u", c.key, u32(row));
                    break;
                }
                linked[row] = true;
                const Person& p = s.people[row];
                if (!p.alive() || p.company != i)
                    say(m_faults, "company %u: row %u in the list of its people is none of them", c.key, u32(row));
                ++count;
                leaders += p.marks & Marks::Leads ? 1 : 0;
            }
            if (c.count != std::min(count, 0xffu))
                say(m_faults, "company %u counts %u people and has %u", c.key, u32(c.count), count);
            if (count && leaders != 1)
                say(m_faults, "company %u has %u leaders", c.key, leaders);
        }
        for (size_t i = 0; i < s.people.size(); ++i)
            if (s.people[i].alive() && s.people[i].company != none && !linked[i])
                say(m_faults, "person %u is missing in the list of his company", s.people[i].serial);
    }

    // The companies of each vertex.
    void lists()
    {
        xr_vector<bool> listed(s.companies.size());
        for (size_t i = 0; i < s.first_at.size(); ++i)
        {
            Index last = none;
            for (Index row = s.first_at[i]; row != none; last = row, row = s.companies[row].beside)
            {
                if (row >= s.companies.size() || listed[row])
                {
                    say(m_faults, "vertex %zu: the list of its companies does not end, row %u", i, u32(row));
                    break;
                }
                listed[row] = true;
                const Company& c = s.companies[row];
                if (c.way == Way::Gone || c.vertex != i)
                    say(m_faults, "vertex %zu: row %u in the list of its companies is not there", i, u32(row));
                if (last != none && row < last)
                    say(m_faults, "vertex %zu: the list of its companies is not in order", i);
            }
        }
        for (size_t i = 0; i < s.companies.size(); ++i)
            if (const Company& c = s.companies[i]; c.way != Way::Gone && c.vertex != none && !listed[i])
                say(m_faults, "company %u is missing in the list of vertex %u", c.key, u32(c.vertex));
    }

    // ---- places and communities

    void places()
    {
        struct Counts
        {
            u32 stay = 0, coming = 0, beasts = 0, garrison = 0;
            bool fights = false;
        };
        xr_vector<Counts> counts(s.places.size());
        for (const Company& c : s.companies)
        {
            if (c.way == Way::Gone)
                continue;
            if (c.goal < counts.size() && c.goal != c.place)
                ++counts[c.goal].coming;
            if (c.place >= counts.size() || c.way == Way::Walks || c.vertex == none ||
                c.vertex != m.places[c.place].vertex)
                continue;
            Counts& there = counts[c.place];
            ++there.stay;
            there.fights = there.fights || c.way == Way::Fights;
            if (c.family != none8)
                ++there.beasts;
            else if (c.community != none8 && c.community == s.places[c.place].owner)
                there.garrison += c.count;
        }
        for (size_t i = 0; i < s.places.size(); ++i)
        {
            const PlaceState& state = s.places[i];
            const pcstr name = m.places[i].name.c_str();
            const auto agrees = [&](const pcstr what, const u32 is, const u32 found) {
                if (is != std::min(found, 0xffu))
                    say(m_faults, "place %s: %u %s are counted and %u are there", name, is, what, found);
            };
            agrees("companies", state.stay, counts[i].stay);
            agrees("companies on the way", state.coming, counts[i].coming);
            agrees("packs", state.beasts, counts[i].beasts);
            if (!counts[i].fights) // who falls is counted when it is over
                agrees("people of the owner", state.garrison, counts[i].garrison);
            if (!fits(state.owner, r.communities.size()) || !fits(state.first_owner, r.communities.size()))
                say(m_faults, "place %s: its owner lies outside its table", name);
            if (std::ranges::any_of(state.board, [&](const u32 entry) { return entry >= s.next_entry; }))
                say(m_faults, "place %s: what is not written yet is known there", name);
        }
    }

    void communities()
    {
        xr_vector<u32> alive(s.populations.size());
        for (const Person& p : s.people)
            if (p.alive() && p.community < alive.size())
                ++alive[p.community];
        for (size_t i = 0; i < s.populations.size(); ++i)
        {
            const pcstr name = r.communities[i].name.c_str();
            if (s.populations[i].alive != alive[i])
                say(m_faults, "community %s: %u are counted and %u live", name, u32(s.populations[i].alive), alive[i]);
            const Campaign& war = s.campaigns[i];
            if (!fits(war.attacker, r.communities.size()) || !fits(war.defender, r.communities.size()) ||
                !fits(war.stake, m.places.size()) || !fits(war.base, m.places.size()))
                say(m_faults, "community %s: its campaign lies outside a table", name);
            if (war.stage != WarStage::None && !dated(EventKind::Campaign, u32(i)))
                say(m_faults, "community %s: nothing goes on with its campaign", name);
        }
    }

    void stores()
    {
        for (size_t i = 0; i < s.stores.size(); ++i)
        {
            const Store& store = s.stores[i];
            if (store.place >= m.places.size())
                say(m_faults, "store %zu is at no place", i);
            if (store.ordered >> Limits::goods)
                say(m_faults, "store %zu waits for a good there is not", i);
            for (u32 good = 0; good < Limits::goods; ++good)
                if (store.days[good] < 0 || store.index[good] <= 0)
                    say(m_faults, "store %zu: good %u is there for %d days, its supply is %d", i, good,
                        store.days[good], store.index[good]);
        }
        if (!differ(s.stores, &Store::place))
            say(m_faults, "a place has two stores");
        for (size_t i = 0; i < s.hazards.size(); ++i)
            if (!fits(s.hazards[i].level, m.levels.size()))
                say(m_faults, "hazard %zu: its level lies outside its table", i);
    }

    // ---- what goes on between them

    void fights()
    {
        m_fighting.resize(s.companies.size());
        for (const Fight& fight : s.fights)
        {
            for (const auto& side : fight.sides)
                for (const Index row : side)
                    if (row < s.companies.size())
                        m_fighting[row] = true;
                    else if (row != none)
                        say(m_faults, "fight %u: company %u of it lies outside its table", fight.key, u32(row));
            if (!fight.key || fight.key >= s.next_fight)
                say(m_faults, "fight %u has a key that was not given yet", fight.key);
            if (!fits(fight.place, m.places.size()) || !fits(fight.vertex, m.vertices.size()) || fight.home > 2)
                say(m_faults, "fight %u: where it is lies outside a table", fight.key);
            if (!dated(EventKind::Round, fight.key, fight.next))
                say(m_faults, "fight %u has no next round", fight.key);
        }
        if (!differ(s.fights, &Fight::key))
            say(m_faults, "two fights have one key");
    }

    void bonds()
    {
        for (const Truce& truce : s.truces)
            if (s.company_keyed(truce.a) == none || s.company_keyed(truce.b) == none)
                say(m_faults, "of the companies %u and %u, which have a truce, one is gone", truce.a, truce.b);
        for (const Pursuit& pursuit : s.pursuits)
            if (s.company_keyed(pursuit.company) == none)
                say(m_faults, "company %u is gone and looks for person %u", pursuit.company, pursuit.whom);
        for (const Absent& who : s.absent)
            if (who.home >= m.places.size() || !fits(who.place, m.places.size()) || who.company >= s.next_company)
                say(m_faults, "the absence of company %u lies outside a table", who.company);
        for (const Departed& gone : s.departed)
            if (s.person(gone.serial) != none || gone.serial >= s.next_serial ||
                (gone.name && gone.name >= s.text.size()))
                say(m_faults, "person %u has gone and is still there, or has no name", gone.serial);
        if (!ascending(s.departed, &Departed::serial))
            say(m_faults, "those who have gone are not in order");
        for (const Offer& offer : s.offers)
            if (!offer.key || offer.key >= s.next_offer || !fits(offer.place, m.places.size()) ||
                offer.good >= Limits::goods)
                say(m_faults, "offer %u lies outside a table", offer.key);
        if (!differ(s.offers, &Offer::key))
            say(m_faults, "two offers have one key");
    }

    void births()
    {
        for (size_t i = 0; i < s.vacancies.size(); ++i)
        {
            const Vacancy& vacancy = s.vacancies[i];
            if (vacancy.calling == none8)
                continue;
            if (vacancy.calling >= r.callings.size() || vacancy.place >= m.places.size() ||
                vacancy.community >= r.communities.size() || (vacancy.section && vacancy.section >= s.text.size()))
                say(m_faults, "vacancy %zu lies outside a table", i);
            if (!dated(EventKind::Succession, u32(i)))
                say(m_faults, "vacancy %zu: nobody will ever ask who comes", i);
        }
        for (const Birth& birth : s.births)
        {
            if (!birth.intent || birth.intent >= s.next_intent)
                say(m_faults, "birth %u was not asked for", birth.intent);
            if (!fits(birth.place, m.places.size()) || !fits(birth.from, m.places.size()) ||
                !fits(birth.community, r.communities.size()) || !fits(birth.family, r.families.size()) ||
                !fits(birth.vacancy, s.vacancies.size()))
                say(m_faults, "birth %u lies outside a table", birth.intent);
            if ((birth.community == none8) == (birth.family == none8))
                say(m_faults, "birth %u is neither of people nor of beasts", birth.intent);
            if (since(s.now, birth.since) > answered_in && !std::ranges::binary_search(m_awaited, birth.intent))
                say(m_faults, "birth %u has no answer for %u hours", birth.intent, since(s.now, birth.since) / hour);
        }
        if (!differ(s.births, &Birth::intent))
            say(m_faults, "two births have one number");
    }

    void words()
    {
        for (const Entry& entry : s.journal)
            if (entry.number >= s.next_entry || !fits(entry.place, m.places.size()) ||
                !fits(entry.vertex, m.vertices.size()) || entry.kind >= EntryKind::Count ||
                entry.who >= s.next_serial || entry.whom >= s.next_serial)
                say(m_faults, "entry %u of the journal lies outside a table", entry.number);
        if (!ascending(s.journal, &Entry::number))
            say(m_faults, "the journal is not in order");
        for (const Said& line : s.said)
            if (line.number >= s.air.next_said || line.text >= r.texts.size() || !fits(line.place, m.places.size()) ||
                !fits(line.channel, r.communities.size()))
                say(m_faults, "line %u of the air lies outside a table", line.number);
        if (!ascending(s.said, &Said::number))
            say(m_faults, "the lines of the air are not in order");
        for (const Talk& talk : s.talks)
        {
            if (talk.key >= s.air.next_talk || talk.row >= r.stories.size() || !fits(talk.place, m.places.size()))
                say(m_faults, "talk %u lies outside a table", talk.key);
            if (talk.next > s.now && !dated(EventKind::Talk, talk.key, talk.next))
                say(m_faults, "talk %u: its next line never comes", talk.key);
        }
        if (s.talks.size() > Limits::talks || !differ(s.talks, &Talk::key))
            say(m_faults, "%zu talks are too many, or two have one key", s.talks.size());
    }

public:
    Checking(const Life& life, Faults& faults, const std::span<const u32> awaited)
        : s(life.s), r(life.r), m(life.m), m_faults(faults), m_awaited(awaited)
    {
    }

    void run()
    {
        if (!tables())
            return;
        events();
        fights(); // says who fights, before the companies are asked
        people();
        seats();
        companies();
        places();
        communities();
        stores();
        bonds();
        births();
        words();
    }
};
} // namespace
} // namespace life::checks

namespace life
{
void check(const Life& life, Faults& faults, const std::span<const u32> awaited)
{
    checks::Checking{life, faults, awaited}.run();
}
} // namespace life
