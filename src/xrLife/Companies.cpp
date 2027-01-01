// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The company: whom it has, who leads it, where it goes and what comes of it (LIFE.md, 8, 9 and 13). Where it is
// at any moment follows from `vertex`, `to` and `left`: nothing changes here but at the points of a way, at the end of
// a stay and by what others do to it.

#include "stdafx.h"
#include "Systems.h"

namespace life::companies
{
namespace
{
// configs\engine\life_choice.ltx
struct Companies
{
    Ivector2 between, found_nothing, patrol_places, avenges_within;
    Time in_vain, unborn, bound, unrelieved, guide_waits, with_others, sent, morning, camps, late;
    s32 camp_rest, avenges, avenges_by_loyalty, avenges_by_courage;

    void Read(const Tuning::Section& in)
    {
        in(between, "between", 0, 100000);
        in(found_nothing, "found_nothing", 0, 100000);
        read_time(in, in_vain, "in_vain", hour);
        read_time(in, unborn, "unborn", hour);
        read_time(in, bound, "bound", hour);
        read_time(in, unrelieved, "unrelieved", hour);
        read_time(in, guide_waits, "guide_waits", hour);
        read_time(in, with_others, "with_others", hour);
        read_time(in, sent, "sent", hour);
        read_time(in, morning, "morning", hour);
        read_time(in, camps, "camps", hour);
        read_time(in, late, "late", day);
        in(camp_rest, "camp_rest", 0, 1000);
        in(patrol_places, "patrol_places", 1, 1000);
        in(avenges, "avenges");
        in(avenges_by_loyalty, "avenges_by_loyalty");
        in(avenges_by_courage, "avenges_by_courage");
        in(avenges_within, "avenges_within", 0, 1000);
    }
};
const Tuning::Table<Companies> g_companies{"engine_life_companies"};

[[nodiscard]] const CompanyMeasures& measures(const Life& life) { return life.r.measures.companies; }

// Who is never united with others.
constexpr u16 apart = Flags::Held | Flags::Online | Flags::Asked | Flags::Protected | Flags::Foreign | Flags::Player |
    Flags::Resident | Flags::Stranger | Flags::Awaits | Flags::Led | Flags::Captive;

struct Errand
{
    Index goal = none;
    u8 outing = none8;
    Urgency urgency = Urgency::Wish;
    Time stays = 0;
    u16 flags = 0; // Flags::Home
};

bool depart(Life& life, Index company, const Errand& errand);
void walk(Life& life, Index company, bool meets);
void homeward(Life& life, Index company, Urgency urgency);
void elsewhere(Life& life, Index company, Index without);

// ---- who and where --------------------------------------------------------------------------------------------------

// Whom the core leads, as long as he is not in a fight.
[[nodiscard]] bool ours(const State& s, const Index company)
{
    if (company >= s.companies.size())
        return false;
    const Company& c = s.companies[company];
    return (c.way == Way::Stays || c.way == Way::Walks) && !(c.flags & (Flags::Held | Flags::Player));
}

[[nodiscard]] bool sent_to(const Life& life, const Company& c, const OutingKind kind)
{
    return c.outing < life.r.outings.size() && life.r.outings[c.outing].kind == kind;
}

[[nodiscard]] bool speaks(const Life& life, const Company& c)
{
    return c.community < life.communities() && life.r.communities[c.community].speaks;
}


[[nodiscard]] Time morning(Life& life, const Index company)
{
    return next_at(life.s.now, measures(life).night.to * hour) +
        life.dice(life.s.companies[company]).below(g_companies->morning);
}

// Between two outings.
[[nodiscard]] Time pause(Life& life, const Index company)
{
    return Time(roll(life.dice(life.s.companies[company]), g_companies->between)) * minute;
}

[[nodiscard]] Time between(const Life& life, const Company& c, const Index from, const Index to)
{
    const size_t places = life.m.places.size();
    const u32 metres = from < places && to < places && from != to ? life.m.metres(from, to) : 0;
    return metres == ~0u ? 0 : roads::travel(life, c, metres);
}

[[nodiscard]] xr_vector<Index> people_of(const State& s, const Index company)
{
    xr_vector<Index> all;
    for (Index i = s.companies[company].first; i < s.people.size(); i = s.people[i].next)
        all.push_back(i);
    return all;
}

// Those who go with it and are where it is.
[[nodiscard]] xr_vector<Index> train(const State& s, const Index company)
{
    xr_vector<Index> all;
    const Index vertex = s.companies[company].vertex;
    for (Index i = vertex < s.first_at.size() ? s.first_at[vertex] : none; i < s.companies.size();
        i = s.companies[i].beside)
        if (ours(s, i) && s.companies[i].flags & Flags::Led && s.companies[i].with == company)
            all.push_back(i);
    return all;
}

// Whether one that goes with another still is where that one is.
[[nodiscard]] bool together(const State& s, const Company& c)
{
    if (c.with >= s.companies.size())
        return false;
    const Company& lead = s.companies[c.with];
    return lead.way == c.way && !(lead.flags & Flags::Online) &&
        (c.way == Way::Walks ? lead.vertex == c.vertex && lead.to == c.to : lead.place == c.place);
}

// A company before others have their say: whether it is still at the same afterwards.
class Present
{
    Index m_company;
    u32 m_key;
    u8 m_generation;
    Way m_way;

public:
    Present(const State& s, const Index company) :
        m_company(company), m_key(s.companies[company].key), m_generation(s.companies[company].generation),
        m_way(s.companies[company].way)
    {
    }
    [[nodiscard]] bool lasts(const State& s) const
    {
        const Company& c = s.companies[m_company];
        return c.key == m_key && c.generation == m_generation && c.way == m_way && !(c.flags & Flags::Led);
    }
};

// Whoever has a goal and is not there yet is counted by it, so a goal and a place change in here alone.
template <typename Change>
void moved(Life& life, const Index company, const Change& change)
{
    State& s = life.s;
    Company& c = s.companies[company];
    const auto coming = [&]() -> u8* {
        return c.way != Way::Gone && c.goal < s.places.size() && c.goal != c.place ? &s.places[c.goal].coming : nullptr;
    };
    if (u8* const count_there = coming(); count_there && *count_there)
        --*count_there;
    change(c);
    if (u8* const count_there = coming(); count_there && *count_there != 0xff)
        ++*count_there;
}

void date(Life& life, const Index company, const EventKind kind, const Time at)
{
    life.at(std::max(at, life.s.now), kind, company, life.s.companies[company].generation);
}

// When it should be back at the latest: from then on whoever lives at its home looks for it.
void expect(Life& life, const Index company, const bool sets_out)
{
    Company& c = life.s.companies[company];
    // (Whoever stays with another has no end of his own.)
    if (c.flags & Flags::Led && c.way == Way::Stays)
        return;
    if (c.family != none8 || c.home == none || c.until == never || !speaks(life, c) ||
        c.flags & (Flags::Held | Flags::Foreign | Flags::Player | Flags::Stranger))
    {
        c.missed = 0;
        return;
    }
    if (!sets_out && !c.missed)
        return;
    const bool walks = c.way == Way::Walks, camps_out = !walks && c.goal != none && c.goal != c.place;
    const Index last = walks || camps_out ? c.goal : c.place;
    const Time there = walks ? life.s.now + between(life, c, c.came_from, c.goal) + c.until :
        c.until + (camps_out ? between(life, c, c.place, c.goal) + g_companies->camps : 0);
    const Time back = there + between(life, c, last, c.home) + g_companies->late;
    c.missed = sets_out ? back : std::max(c.missed, back);
    if (sets_out)
        life.at(c.missed, EventKind::Missing, c.key);
}

// It stays where it is until then.
void remain(Life& life, const Index company, const Time until)
{
    Company& c = life.s.companies[company];
    ++c.generation;
    c.until = until;
    expect(life, company, false);
    if (until != never)
        date(life, company, EventKind::Stay, until);
}

// It stands on the road and is asked again after that time.
void stand(Life& life, const Index company, const Time how_long)
{
    Company& c = life.s.companies[company];
    ++c.generation;
    c.to = none;
    c.left = life.s.now;
    if (c.flags & Flags::Online)
        date(life, company, EventKind::Stay, life.s.now + measures(life).watched);
    else
        date(life, company, EventKind::Leg, life.s.now + how_long);
}

void wait(Life& life, const Index company, const Time how_long)
{
    if (life.s.companies[company].way == Way::Stays)
        remain(life, company, life.s.now + how_long);
    else
        stand(life, company, how_long);
}

// It has nothing in hand.
void free_hands(Life& life, const Index company)
{
    moved(life, company, [](Company& c) {
        c.goal = none;
        c.outing = none8;
        c.stage = 0;
        c.purpose = 0;
        c.urgency = Urgency::Wish;
        c.flags = u16(c.flags & ~(Flags::Home | Flags::Camping | Flags::Told));
        std::ranges::fill(c.reasons, Reason::Base);
    });
}

// Everybody gets up, and the place is left.
void get_up(Life& life, const Index company)
{
    State& s = life.s;
    for (Index i = s.companies[company].first; i < s.people.size(); i = s.people[i].next)
        days::rise(life, i);
    if (s.companies[company].place == none)
        return;
    places::leave(life, company);
    moved(life, company, [](Company& c) {
        c.came_from = c.place;
        c.place = none;
    });
}

void settle_in(Life& life, const Index company, const Index place, const Time until)
{
    State& s = life.s;
    if (s.companies[company].place != none && s.companies[company].place != place)
        get_up(life, company);
    moved(life, company, [&](Company& c) {
        c.way = Way::Stays;
        c.place = place;
        c.to = none;
        c.left = s.now;
        c.until = until;
        ++c.generation;
    });
    s.routes[company] = {};
    if (const Index vertex = life.m.places[place].vertex; s.companies[company].vertex != vertex)
        roads::enter(life, company, vertex);
    places::enter(life, company, place);
    expect(life, company, false);
    if (until != never)
        date(life, company, EventKind::Stay, until);
    life.intend(company, intent::Arrive{place, until});
    days::all(life, company);
}

// ---- whom it has ----------------------------------------------------------------------------------------------------

// Whether it belongs to a household, and whether it may leave at all.
void bind(Life& life, const Index company)
{
    State& s = life.s;
    Company& c = s.companies[company];
    if (c.family != none8)
        return;
    bool household = c.home < life.m.places.size() && life.m.places[c.home].kinds & Kinds::Base;
    // (Before the world is composed nobody knows yet whose a base is.)
    if (const u8 owner = household ? s.places[c.home].owner : none8; owner != c.community)
        household = household && owner == none8 && !s.generation;
    bool rooted = false;
    for (Index i = c.first; i < s.people.size(); i = s.people[i].next)
        rooted = rooted || s.people[i].freedom >= Freedom::Tethered;

    const bool changes = household != bool(c.flags & Flags::Household);
    c.flags = u16(c.flags & ~(Flags::Household | Flags::Resident));
    if (household)
        c.flags = u16(c.flags | Flags::Household);
    if (rooted)
        c.flags = u16(c.flags | Flags::Resident);
    if (changes)
        for (const Index i : people_of(s, company))
            if (s.people[i].freedom < Freedom::Tethered)
                people::set_freedom(life, i, Freedom::Free);
}

void live_at(Life& life, const Index company, const Index place)
{
    State& s = life.s;
    const Index was = std::exchange(s.companies[company].home, place);
    for (Index i = s.companies[company].first; i < s.people.size(); i = s.people[i].next)
        if (Person& person = s.people[i];
            person.freedom < Freedom::Tethered && (person.home == was || person.home == none))
            person.home = place;
    bind(life, company);
}

void choose_leader(State& s, const Index company)
{
    const Index leads = leader(s, s.companies[company]);
    for (Index i = s.companies[company].first; i < s.people.size(); i = s.people[i].next)
        s.people[i].marks = u8(i == leads ? s.people[i].marks | Marks::Leads : s.people[i].marks & ~Marks::Leads);
}

// The game has a company on the level as a whole, with everybody in it.
void show_online(State& s, const Index company)
{
    const bool online = s.companies[company].flags & Flags::Online;
    for (Index i = s.companies[company].first; i < s.people.size(); i = s.people[i].next)
        s.people[i].marks = u8(online ? s.people[i].marks | Marks::Online : s.people[i].marks & ~Marks::Online);
}

[[nodiscard]] Serial leader_of(const State& s, const Index company)
{
    const Index leads = leader(s, s.companies[company]);
    return leads == none ? nobody : s.people[leads].serial;
}

[[nodiscard]] bool may_unite(const Life& life, const Index from, const Index into)
{
    const State& s = life.s;
    if (from == into || !ours(s, from) || !ours(s, into))
        return false;
    const Company &a = s.companies[from], &b = s.companies[into];
    return a.family == none8 && b.family == none8 && a.community == b.community && a.community < life.communities() &&
        !((a.flags | b.flags) & apart) && !a.loads && !b.loads && a.count && b.count &&
        u32(a.count) + b.count <= life.r.communities[a.community].most;
}

// Both are at one place: all of the first go over to the second.
void unite(Life& life, const Index from, const Index into)
{
    State& s = life.s;
    journal::write(life, {.kind = EntryKind::Joined, .weight = g_weights->joined_company,
        .place = s.companies[into].place, .vertex = s.companies[into].vertex, .who = leader_of(s, from),
        .whom = leader_of(s, into), .about = s.companies[into].key, .flags = EntryFlags::Company});
    life.intend(from, intent::Merge{s.companies[into].object});
    const Index lived = s.companies[from].home, lives = s.companies[into].home;
    for (const Index person : people_of(s, from))
    {
        remove(life, from, person);
        if (Person& p = s.people[person]; p.home == lived && p.freedom < Freedom::Tethered)
            p.home = lives;
        add(life, into, person);
    }
}

// ---- those who go together ------------------------------------------------------------------------------------------

// Its own master from now on, where it is.
void loosen(Life& life, const Index company)
{
    State& s = life.s;
    Company& c = s.companies[company];
    if (!(c.flags & (Flags::Led | Flags::Captive)))
        return;
    // (Where he was led to is no goal of his.)
    if (c.flags & Flags::Captive)
        free_hands(life, company);
    c.flags = u16(c.flags & ~(Flags::Led | Flags::Captive));
    c.with = none;
    if (!ours(s, company))
        return;
    if (c.way == Way::Stays)
        remain(life, company, c.flags & Flags::Camping ? morning(life, company) : s.now + measures(life).moment);
    else if (c.to != none && c.to != c.vertex && !(c.flags & Flags::Online))
    {
        ++c.generation;
        date(life, company, EventKind::Leg, c.left + roads::travel(life, c, read::metres(life.m, c.vertex, c.to)));
    }
    else
        stand(life, company, measures(life).moment);
}

void loosen_all(Life& life, const Index lead)
{
    State& s = life.s;
    for (size_t i = 0; i < s.companies.size(); ++i)
        if (const Company& c = s.companies[i]; c.way != Way::Gone && c.flags & Flags::Led && c.with == lead)
            loosen(life, Index(i));
}

// Whoever it went with is somewhere else: it goes on with the errand, or home as he does.
void on_its_own(Life& life, const Index company)
{
    const State& s = life.s;
    const Index lead = s.companies[company].with;
    const bool home = lead < s.companies.size() && s.companies[lead].way != Way::Gone &&
        s.companies[lead].flags & Flags::Home;
    loosen(life, company);
    if (home)
        homeward(life, company, Urgency::Need);
}

// Whoever goes with another is at the same point, on the same stretch, on the way to the same end.
void keep_up(Life& life, const Index company, const Index lead)
{
    State& s = life.s;
    const bool sets_out = s.companies[company].place != none && s.companies[company].place == s.companies[company].home;
    if (s.companies[company].way == Way::Stays)
        get_up(life, company);
    const Company ahead = s.companies[lead];
    const bool sent = s.companies[company].way != Way::Walks || s.companies[company].goal != ahead.goal;
    if (s.companies[company].vertex != ahead.vertex)
    {
        roads::enter(life, company, ahead.vertex);
        life.intend(company, intent::Stand{ahead.vertex});
    }
    moved(life, company, [&](Company& c) {
        constexpr u16 shared = Flags::Camping | Flags::Home;
        c.way = Way::Walks;
        c.goal = ahead.goal;
        c.to = ahead.to;
        c.left = ahead.left;
        c.until = ahead.until;
        c.urgency = ahead.urgency;
        c.flags = u16((c.flags & ~shared) | (ahead.flags & shared));
        // (Who sees somebody home has an errand of his own.)
        if (ahead.outing != none8)
        {
            c.outing = ahead.outing;
            c.stage = ahead.stage;
            c.purpose = ahead.purpose;
            std::ranges::copy(ahead.reasons, c.reasons);
        }
    });
    s.routes[company] = s.routes[lead];
    if (!sent)
        return;
    expect(life, company, sets_out);
    life.intend(company, intent::Go{ahead.goal, s.companies[company].outing});
}

void bring_along(Life& life, const Index company)
{
    for (const Index other : train(life.s, company))
        keep_up(life, other, company);
}

// ---- on the way -----------------------------------------------------------------------------------------------------

// Whether it stops for the night: whoever goes on in the dark has a reason (LIFE.md, 9).
[[nodiscard]] bool stops(const Life& life, const Company& c, const Index goal)
{
    if (c.family != none8 || !measures(life).night(life.s.now) || c.flags & Flags::Online ||
        c.urgency == Urgency::Danger || c.community >= life.communities() || !life.r.communities[c.community].needs)
        return false;
    if (c.outing >= life.r.outings.size())
    {
        if (c.urgency == Urgency::Order && !(c.flags & Flags::Stranger))
            return false;
    }
    else if (const OutingKind kind = life.r.outings[c.outing].kind;
        kind == OutingKind::Raid || kind == OutingKind::Missing || kind == OutingKind::Answer)
        return false;
    if (!life.r.steps[std::min<u32>(c.step, Limits::steps - 1)].night_road || goal >= life.m.places.size())
        return true;
    if (c.place != none)
    {
        const u32 metres = life.m.metres(c.place, goal);
        return metres > measures(life).near_enough;
    }
    const Index vertex = life.m.places[goal].vertex;
    const std::span<const u32> metres = roads::around(life.m, c.vertex, measures(life).near_enough);
    return vertex >= metres.size() || metres[vertex] > measures(life).near_enough;
}

// By a fire that is near, else where it is. True: it has stopped; false: it goes on, be it as far as the fire.
bool makes_camp(Life& life, const Index company)
{
    State& s = life.s;
    if (!stops(life, s.companies[company], s.companies[company].goal))
        return false;
    const Index place = choice::camp(life, company);
    if (place != none)
    {
        const Index vertex = life.m.places[place].vertex;
        if (vertex == s.companies[company].vertex)
        {
            const xr_vector<Index> others = train(s, company);
            s.companies[company].flags = u16(s.companies[company].flags | Flags::Camping);
            settle_in(life, company, place, morning(life, company));
            for (const Index other : others)
            {
                s.companies[other].flags = u16(s.companies[other].flags | Flags::Camping);
                settle_in(life, other, place, never);
            }
            meetings::at_place(life, company, place);
            return true;
        }
        Route there;
        if (roads::search(life, company, s.companies[company].vertex, vertex, there) != ~0u && there.count)
        {
            // From the next point on it looks around again.
            there.count = 1;
            s.routes[company] = there;
            return false;
        }
    }
    const Time dawn = morning(life, company);
    s.companies[company].flags = u16(s.companies[company].flags | Flags::Camping);
    stand(life, company, since(dawn, s.now));
    bring_along(life, company);
    return true;
}

void break_camp(Life& life, const Index company)
{
    State& s = life.s;
    s.companies[company].flags = u16(s.companies[company].flags & ~Flags::Camping);
    for (Index i = s.companies[company].first; i < s.people.size(); i = s.people[i].next)
        people::satisfy(life, s.people[i], Need::Rest, g_companies->camp_rest);
}

// Nobody goes into an emission: they wait at the border.
bool waits_at_border(Life& life, const Index company)
{
    const State& s = life.s;
    const Company& c = s.companies[company];
    const Route& route = s.routes[company];
    const Index ahead = life.m.vertices[route.points[route.at]].level;
    if (ahead == life.m.vertices[c.vertex].level || c.urgency == Urgency::Danger || c.community >= life.communities() ||
        life.r.communities[c.community].spared || !hazards::raging(life, ahead))
        return false;
    stand(life, company, since(hazards::over(life, ahead), s.now) + measures(life).parting);
    bring_along(life, company);
    return true;
}

// At its goal, with all who go with it.
void come(Life& life, const Index company)
{
    State& s = life.s;
    const Index place = s.companies[company].goal;
    const Time length = s.companies[company].until;
    const bool pack = s.companies[company].family != none8;
    const xr_vector<Index> others = train(s, company);
    const auto comes_home = [&](const Index one) {
        // An errand at home is one all the same.
        if (s.companies[one].outing == none8 || one != company)
            free_hands(life, one);
        s.companies[one].missed = 0;
        bind(life, one);
    };

    s.companies[company].flags = u16(s.companies[company].flags & ~(Flags::Camping | Flags::Home));
    settle_in(life, company, place, length == never ? never : s.now + std::max(length, measures(life).moment));
    const bool home = !pack && s.companies[company].home == place;
    if (home)
        comes_home(company);
    for (const Index other : others)
    {
        s.companies[other].flags = u16(s.companies[other].flags & ~(Flags::Camping | Flags::Home));
        settle_in(life, other, place, never);
        if (!home && s.companies[other].home != place)
            continue;
        loosen(life, other);
        free_hands(life, other);
        if (s.companies[other].home != place)
            continue;
        comes_home(other);
        remain(life, other, s.now + pause(life, other));
    }

    // Whom it relieves goes home.
    if (sent_to(life, s.companies[company], OutingKind::Relief))
    {
        xr_vector<Index> relieved;
        places::each_at(s, life.m, place, [&](const Index i, const Company& other) {
            if (i != company && ours(s, i) && other.way == Way::Stays && !(other.flags & Flags::Led) &&
                other.community == s.companies[company].community && other.home != place &&
                sent_to(life, other, OutingKind::Relief))
                relieved.push_back(i);
        });
        for (const Index i : relieved)
            homeward(life, i, Urgency::Need);
    }
    meetings::at_place(life, company, place);
}

// From a point of its way to the next one, if nobody and nothing holds it up.
void walk(Life& life, const Index company, const bool meets)
{
    State& s = life.s;
    const Index goal = s.companies[company].goal, vertex = life.m.places[goal].vertex;
    if (s.companies[company].vertex == vertex)
    {
        come(life, company);
        return;
    }
    if (s.routes[company].at >= s.routes[company].count)
    {
        Route found;
        if (!roads::route(life, company, vertex, found) || !found.count)
        {
            elsewhere(life, company, goal);
            return;
        }
        s.routes[company] = found;
    }
    if (meets)
    {
        const Present present(s, company);
        meetings::on_road(life, company);
        if (!present.lasts(s))
            return;
    }
    if (s.companies[company].family == none8 && (makes_camp(life, company) || waits_at_border(life, company)))
        return;

    Company& c = s.companies[company];
    Route& ahead = s.routes[company];
    c.to = ahead.points[ahead.at++];
    c.left = s.now;
    c.flags = u16(c.flags & ~Flags::Camping);
    const u32 metres = std::max(read::metres(life.m, c.vertex, c.to), 1u);
    date(life, company, EventKind::Leg, s.now + std::max<Time>(roads::travel(life, c, metres), 1));
    bring_along(life, company);
}

// It sets out from where it stands, or turns round in the middle of a stretch when that is the shorter way. False:
// there is no way there, and nothing has changed.
bool depart(Life& life, const Index company, const Errand& errand)
{
    State& s = life.s;
    if (errand.goal >= life.m.places.size())
        return false;
    const Company was = s.companies[company];
    const bool sets_out = was.place != none && was.place == was.home, online = was.flags & Flags::Online;
    const auto takes = [&](Company& c) {
        c.goal = errand.goal;
        c.outing = errand.outing;
        c.urgency = errand.urgency;
        c.until = errand.stays;
        c.flags = u16((c.flags & ~(Flags::Home | Flags::Camping | Flags::Told)) | errand.flags);
        ++c.generation;
    };
    if (was.way == Way::Stays && was.place == errand.goal)
    {
        moved(life, company, takes);
        const Time until = errand.stays == never ? never : s.now + std::max(errand.stays, measures(life).moment);
        remain(life, company, until);
        life.intend(company, intent::Arrive{was.place, until});
        return true;
    }

    const Index goal = life.m.places[errand.goal].vertex;
    Route back, onward;
    const u32 from_here = roads::search(life, company, was.vertex, goal, back);
    const bool halfway = was.way == Way::Walks && !online && was.to != none && was.to != was.vertex;
    bool turns = false;
    Time length = 0, spent = 0;
    if (halfway)
    {
        const u32 metres = std::max(read::metres(life.m, was.vertex, was.to), 1u);
        length = std::max<Time>(roads::travel(life, was, metres), 1);
        spent = std::min(since(s.now, was.left), length);
        const u32 behind = u32(u64(metres) * spent / length);
        const u32 from_there = roads::search(life, company, was.to, goal, onward);
        if (from_here == ~0u && from_there == ~0u)
            return false;
        turns = from_there == ~0u ||
            (from_here != ~0u && u64(from_here) + behind < u64(from_there) + (metres - behind));
    }
    else if (from_here == ~0u)
        return false;

    const xr_vector<Index> others = train(s, company);
    if (was.way == Way::Stays)
        get_up(life, company);
    moved(life, company, [&](Company& c) {
        takes(c);
        c.way = Way::Walks;
        if (turns)
        {
            c.to = was.vertex;
            c.left = s.now - (length - spent);
        }
        else if (!halfway)
        {
            c.to = none;
            c.left = s.now;
        }
    });
    if (turns)
        roads::enter(life, company, was.to);
    s.routes[company] = halfway && !turns ? onward : back;
    expect(life, company, sets_out);
    life.intend(company, intent::Go{errand.goal, errand.outing});
    if (online)
    {
        s.routes[company] = {};
        date(life, company, EventKind::Stay, s.now + measures(life).watched);
        return true;
    }
    for (const Index other : others)
        keep_up(life, other, company);
    if (halfway)
        date(life, company, EventKind::Leg, s.now + (turns ? spent : length - spent));
    else
        walk(life, company, false);
    return true;
}

// ---- home, and what it does when it cannot do what it wanted --------------------------------------------------------

void homeward(Life& life, const Index company, const Urgency urgency)
{
    State& s = life.s;
    if (s.companies[company].home == none)
        if (const Index place = choice::home(life, company); place != none)
            live_at(life, company, place);
    free_hands(life, company);
    const Time rests = pause(life, company);
    const auto goes = [&](const Index home) {
        if (home == none)
            return false;
        if (s.companies[company].way != Way::Stays || s.companies[company].place != home)
            return depart(life, company, {home, none8, urgency, rests, Flags::Home});
        s.companies[company].missed = 0;
        for (const Index other : train(s, company))
        {
            loosen(life, other);
            free_hands(life, other);
        }
        remain(life, company, s.now + rests);
        return true;
    };
    const Index home = s.companies[company].home;
    if (goes(home))
        return;
    // There is no way there any more.
    if (const Index other = choice::home(life, company); other != none && other != home)
    {
        live_at(life, company, other);
        if (goes(other))
            return;
    }
    wait(life, company, measures(life).stuck);
}

// Whether the place it is at is good enough to sleep at before it sets out for home.
[[nodiscard]] bool sleeps_here(const Life& life, const Index company)
{
    const State& s = life.s;
    const Company& c = s.companies[company];
    if (c.way != Way::Stays || c.place >= life.m.places.size() || c.afraid > s.now || !stops(life, c, c.home))
        return false;
    const Place& where = life.m.places[c.place];
    return (where.seats_of[u32(SeatKind::Bed)] || where.seats_of[u32(SeatKind::Fire)]) &&
        places::friendly(life, c.community, c.place);
}

// The errand is over.
void head_home(Life& life, const Index company)
{
    free_hands(life, company);
    if (life.s.companies[company].place != life.s.companies[company].home && sleeps_here(life, company))
        remain(life, company, morning(life, company));
    else
    {
        homeward(life, company, Urgency::Need);
        meetings::head_on(life, company);
    }
}

// Nothing to do, or nothing found: the pause after that grows from one hour to eight (LIFE.md, 8).
void rest_at_home(Life& life, const Index company, const bool vain)
{
    State& s = life.s;
    const Company was = s.companies[company];
    const bool once_more = was.outing == none8 && was.purpose == 1;
    const u8 step = !vain ? 0 : once_more ? u8(std::min<u32>(was.stage + 1u, measures(life).longest_pause)) : 1;
    free_hands(life, company);
    Company& c = s.companies[company];
    c.purpose = vain ? 1 : 0;
    c.stage = step;
    remain(life, company, s.now + (vain ? g_companies->in_vain << (step - 1) :
        Time(roll(life.dice(s.companies[company]), g_companies->found_nothing)) * minute));
}

// Carries a choice out. Whose goal is taken by now or cannot be reached chooses again without it.
void carry_out(Life& life, const Index company, choice::Plan plan)
{
    State& s = life.s;
    for (u32 again = 0;; ++again)
    {
        ++s.companies[company].draws;
        if (plan.goal == none)
            break;
        const bool crowds = plan.outing >= life.r.outings.size() || choice::crowds(life.r.outings[plan.outing].kind);
        if (!crowds || choice::room(life, company, plan.goal))
        {
            Company& c = s.companies[company];
            const u32 purpose = std::exchange(c.purpose, plan.purpose);
            const u8 pauses = std::exchange(c.stage, u8(0));
            std::ranges::copy(plan.reasons, c.reasons);
            if (depart(life, company, {plan.goal, plan.outing, plan.urgency, plan.stay}))
            {
                meetings::head_on(life, company);
                return;
            }
            // (Nothing has come of it: the pauses go on growing.)
            c.purpose = purpose;
            c.stage = pauses;
        }
        if (again == measures(life).tries_again)
            break;
        plan = choice::outing(life, company, plan.goal);
    }
    rest_at_home(life, company, plan.goal != none || plan.purpose == 1);
}

void elsewhere(Life& life, const Index company, const Index without)
{
    State& s = life.s;
    const Company& c = s.companies[company];
    if (c.family != none8)
    {
        moved(life, company, [](Company& pack) { pack.goal = none; });
        wait(life, company, measures(life).fright);
    }
    else if (c.flags & Flags::Foreign)
    {
        free_hands(life, company);
        wait(life, company, measures(life).ask_again); // then the script is asked for another goal
    }
    else if (c.way == Way::Stays && c.place == c.home)
    {
        free_hands(life, company);
        carry_out(life, company, choice::outing(life, company, without));
    }
    else
        homeward(life, company, Urgency::Need);
}

// How long it will stay at the goal it camped before: that was drawn when it set out and is drawn again.
[[nodiscard]] Time stay_of(Life& life, const Index company)
{
    const Company& c = life.s.companies[company];
    if (c.flags & Flags::Home)
        return pause(life, company);
    if (c.outing >= life.r.outings.size())
        return c.flags & Flags::Stranger ? measures(life).first_stay : measures(life).fright;
    const Outing& row = life.r.outings[c.outing];
    const Time most = std::max(row.stay_least, row.stay_most);
    return Time(life.dice(life.s.companies[company]).between(s32(row.stay_least), s32(most)));
}

void go_on(Life& life, const Index company)
{
    const Company was = life.s.companies[company];
    const Time stays = stay_of(life, company);
    if (depart(life, company, {was.goal, was.outing, was.urgency, stays, u16(was.flags & Flags::Home)}))
        meetings::head_on(life, company);
    else
        elsewhere(life, company, was.goal);
}

// ---- what comes next ------------------------------------------------------------------------------------------------

// Whether an emission holds it where it is.
[[nodiscard]] bool sheltered(const Life& life, const Company& c)
{
    if (c.family != none8 || c.place >= life.m.places.size() || c.community >= life.communities() ||
        life.r.communities[c.community].spared)
        return false;
    const Place& where = life.m.places[c.place];
    return where.kinds & (Kinds::Shelter | Kinds::Underground) && hazards::raging(life, where.level);
}

// Whoever has nothing in hand and may be asked.
[[nodiscard]] bool idle(const State& s, const Index company)
{
    if (!ours(s, company) || s.companies[company].flags & Flags::Led)
        return false;
    const Company& c = s.companies[company];
    if (c.way == Way::Walks)
        return c.flags & Flags::Online ? c.goal == none :
            !(c.flags & Flags::Camping) && (c.to == none || c.to == c.vertex);
    if (c.until <= s.now || c.family != none8)
        return true;
    return c.outing == none8 && c.urgency != Urgency::Order && (c.goal == none || c.goal == c.place) && c.first != none;
}

// Those of whom too few are left look for others of theirs at the same fire (LIFE.md, 8). How the world is composed is
// nobody's loss.
bool finds_others(Life& life, const Index company)
{
    State& s = life.s;
    const Company& c = s.companies[company];
    if (!s.generation || c.community >= life.communities() || c.count >= (c.kind < life.r.squads.size() ?
        life.r.squads[c.kind].least : life.r.communities[c.community].least))
        return false;
    Index best = none;
    const auto distance = [&](const Index i) {
        const Company& other = s.companies[i];
        return std::pair(other.step > c.step ? other.step - c.step : c.step - other.step, other.key);
    };
    places::each_at(s, life.m, c.place, [&](const Index i, const Company& other) {
        if (other.home == c.home && other.way == Way::Stays && other.outing == none8 && may_unite(life, company, i) &&
            (best == none || distance(i) < distance(best)))
            best = i;
    });
    if (best == none)
        return false;
    unite(life, company, best);
    return true;
}

// What follows from where it is and what it has begun is done at once. True: it is at home, with everything open.
// Whoever held him is no more, he has been taken elsewhere, or nobody came for him and they are tired of him. Not while
// the player is on his way to him.
[[nodiscard]] bool is_let_go(const Life& life, const Index company)
{
    const State& s = life.s;
    const Company& c = s.companies[company];
    if (!(c.flags & Flags::Captive))
        return false;
    return c.with == none || (c.way == Way::Walks && c.goal == none) ||
        (Time(c.purpose) <= s.now && !(c.first != none && journal::bound(s, c.first)));
}

[[nodiscard]] bool has_to_choose(Life& life, const Index company)
{
    State& s = life.s;
    if (s.companies[company].family != none8)
    {
        if (s.companies[company].way == Way::Walks)
            moved(life, company, [](Company& pack) { pack.goal = none; });
        beasts::next(life, company);
        return false;
    }
    if (s.companies[company].flags & Flags::Foreign && (s.companies[company].goal == none ||
        s.companies[company].goal == s.companies[company].place))
    {
        free_hands(life, company);
        wait(life, company, measures(life).ask_again);
        life.intend(company, intent::Ask{});
        return false;
    }
    if (is_let_go(life, company))
    {
        part(life, company);
        return false;
    }
    if (s.companies[company].way == Way::Walks)
    {
        if (s.companies[company].goal == none)
        {
            homeward(life, company, Urgency::Need);
            return false;
        }
        s.companies[company].to = none;
        ++s.companies[company].generation;
        walk(life, company, false);
        return false;
    }
    // (A squad is told of before its people.)
    if (s.companies[company].first == none)
    {
        remain(life, company, s.now + (s.companies[company].stage ? g_companies->unborn : measures(life).moment));
        s.companies[company].stage = 1;
        return false;
    }
    if (sheltered(life, s.companies[company]))
    {
        const Index level = life.m.places[s.companies[company].place].level;
        remain(life, company, hazards::over(life, level) + measures(life).parting);
        return false;
    }
    if (s.companies[company].flags & Flags::Captive)
    {
        remain(life, company, std::max(Time(s.companies[company].purpose), s.now + g_companies->bound));
        return false;
    }
    if (s.companies[company].flags & Flags::Awaits && air::awaited(life, company))
    {
        remain(life, company, s.now + measures(life).parting);
        return false;
    }
    if (const Company& c = s.companies[company]; c.goal != none && c.goal != c.place)
    {
        go_on(life, company);
        return false;
    }

    // Whoever never leaves lives where he is.
    if (s.companies[company].flags & Flags::Resident)
    {
        if (s.companies[company].home != s.companies[company].place)
            live_at(life, company, s.companies[company].place);
        rest_at_home(life, company, false);
        return false;
    }
    // A home in the hands of an enemy is none.
    if (const Index home = s.companies[company].home; home < s.places.size())
    {
        const u8 owner = s.places[home].owner, community = s.companies[company].community;
        if (owner < life.communities() && owner != community && frame::hostile(life, community, owner) &&
            !(life.m.places[home].kinds & Kinds::Neutral))
            lost_home(life, company);
    }
    if (s.companies[company].home != s.companies[company].place || s.companies[company].home == none)
    {
        head_home(life, company);
        return false;
    }

    bind(life, company);
    if (const Index into = s.companies[company].with; into != none)
    {
        Company& c = s.companies[company];
        if (!may_unite(life, company, into) || s.companies[into].home != c.home ||
            c.stage >= measures(life).longest_hold)
            c.with = none;
        else if (s.companies[into].way == Way::Stays && s.companies[into].place == c.place)
        {
            unite(life, company, into);
            return false;
        }
        else
        {
            ++c.stage;
            remain(life, company, s.now + measures(life).ask_again);
            return false;
        }
    }
    return !finds_others(life, company);
}

// ---- what comes of an errand ----------------------------------------------------------------------------------------

enum class Outcome : u8
{
    Done,
    Vain,
    GoesOn
};

// The next place of a patrol: the nearest of theirs it does not come from.
[[nodiscard]] Index next_of_ring(const Life& life, const Index company)
{
    const State& s = life.s;
    const Company& c = s.companies[company];
    const bool hired = life.r.communities[c.community].council == Council::Contract;
    xr_vector<std::pair<u32, Index>> near_ones;
    for (size_t i = 0; i < s.places.size(); ++i)
    {
        const Index place = Index(i);
        const bool theirs = s.places[i].owner == c.community || (hired && places::friendly(life, c.community, place));
        if (place == c.place || place == c.came_from || place == c.home || !theirs || life.m.places[i].vertex == none ||
            !life.m.mark(place, c.community) || s.places[i].flags & (PlaceFlags::Closed | PlaceFlags::Claimed))
            continue;
        if (const u32 metres = life.m.metres(c.place, place); metres != ~0u)
            near_ones.emplace_back(metres, place);
    }
    std::ranges::sort(near_ones);
    for (const auto& [metres, place] : near_ones)
        if (frame::may(life, company, c.outing, place))
            return place;
    return none;
}

Outcome patrols(Life& life, const Index company)
{
    State& s = life.s;
    places::frighten(life, s.companies[company].place, measures(life).calmed);
    const Company was = s.companies[company];
    // The same number of places for the same people.
    const Ivector2& many = g_companies->patrol_places;
    if (was.stage + 1u >= many.x + was.key % u32(many.y - many.x + 1))
        return Outcome::Done;
    const Index place = next_of_ring(life, company);
    if (place == none || !depart(life, company, {place, was.outing, was.urgency, stay_of(life, company)}))
        return Outcome::Done;
    for (const Index other : train(s, company))
        s.companies[other].stage = u8(was.stage + 1);
    s.companies[company].stage = u8(was.stage + 1);
    meetings::head_on(life, company);
    return Outcome::GoesOn;
}

// An hour more, while nobody else is there to do it.
bool holds_out(Life& life, const Index company, const u32 longest)
{
    Company& c = life.s.companies[company];
    if (c.stage >= longest || life.s.places[c.place].owner != c.community ||
        places::garrison(life, c.place, company) >= places::least_garrison(life, c.place))
        return false;
    ++c.stage;
    remain(life, company, life.s.now + g_companies->unrelieved);
    return true;
}

// Whoever is done with the Zone leaves it here.
void leaves(Life& life, const Index company)
{
    for (const Index person : people_of(life.s, company))
        if (life.s.people[person].freedom < Freedom::Tethered && !(life.s.people[person].marks & Marks::OnDuty) &&
            people::homeward(life, person))
            people::leave(life, person);
}

// Finds those who did not come home, or what is left of them.
bool finds_them(Life& life, const Index company)
{
    State& s = life.s;
    const u32 key = s.companies[company].purpose;
    const Index place = s.companies[company].place, vertex = life.m.places[place].vertex;
    const Serial finder = leader_of(s, company);
    if (!key || finder == nobody)
        return false;
    if (const Index lost = s.company_keyed(key); lost != none)
    {
        const Company& c = s.companies[lost];
        if (c.place != none && c.place == c.home)
            return true; // they have come back by themselves
        if (c.place != place && c.vertex != vertex)
            return false;
        journal::write(life, {.kind = EntryKind::Saved, .cause = Cause::Person, .weight = g_weights->missing_saved,
            .place = place, .vertex = vertex, .who = finder, .whom = leader_of(s, lost), .about = key,
            .flags = EntryFlags::Seen | EntryFlags::Company});
        go_home(life, lost);
        return true;
    }

    const auto told = std::ranges::find_if(s.journal.rbegin(), s.journal.rend(), [&](const Entry& entry) {
        return entry.kind == EntryKind::Missing && entry.flags & EntryFlags::Company && entry.about == key;
    });
    if (told == s.journal.rend())
        return false;
    const auto death = std::ranges::find_if(told, s.journal.rend(), [&](const Entry& entry) {
        return entry.who == told->who && (entry.kind == EntryKind::Killed || entry.kind == EntryKind::Lost);
    });
    if (death == s.journal.rend())
        return false;
    // The whole neighbourhood is searched.
    const Entry fell = *death;
    const Index there = fell.vertex < life.m.vertices.size() ? life.m.vertices[fell.vertex].level :
        fell.place < life.m.places.size() ? life.m.places[fell.place].level : none;
    if (there != life.m.places[place].level)
        return false;
    journal::write(life, {.kind = EntryKind::FoundDead, .cause = fell.cause, .weight = g_weights->missing_dead,
        .place = fell.place, .vertex = fell.vertex, .who = fell.who, .whom = finder, .about = key,
        .flags = EntryFlags::Seen | EntryFlags::Company});
    if (const Index leads = s.person(finder); leads != none && s.person(fell.whom) != none)
    {
        const Companies& m = *g_companies;
        const s32 chance = m.avenges + m.avenges_by_loyalty * people::trait(s.people[leads], Trait::Loyalty) +
            m.avenges_by_courage * people::trait(s.people[leads], Trait::Courage);
        if (life.dice(s.companies[company]).chance(std::clamp(chance, m.avenges_within.x, m.avenges_within.y)))
            journal::pursue(life, company, fell.whom);
    }
    return true;
}

// The end of the time it had for it. What it does there itself is done by now: it has met whom it could meet.
Outcome outcome(Life& life, const Index company, const std::span<const Index> all)
{
    State& s = life.s;
    const Index place = s.companies[company].place;
    switch (life.r.outings[s.companies[company].outing].kind)
    {
    case OutingKind::Trade:
        for (const Index one : all)
            for (const Index person : people_of(s, one))
                goods::trade(life, person, place);
        return Outcome::Done;
    case OutingKind::Search:
        for (const Index one : all)
            goods::search(life, one, place);
        return Outcome::Done;
    case OutingKind::Study: air::studied(life, company); return Outcome::Done;
    case OutingKind::Caravan: goods::deliver(life, company, place); return Outcome::Done;
    case OutingKind::Patrol: return patrols(life, company);
    case OutingKind::Relief:
        return holds_out(life, company, measures(life).longest_watch) ? Outcome::GoesOn : Outcome::Done;
    case OutingKind::Raid:
        if (s.companies[company].purpose != place)
            return Outcome::Vain; // it gathered, and nobody sent it on
        return holds_out(life, company, measures(life).longest_hold) ? Outcome::GoesOn : Outcome::Done;
    case OutingKind::Guide: // (With those he met he has left for their home: set_out.)
        return life.m.places[place].kinds & Kinds::Source && place != s.companies[company].home ? Outcome::Vain :
            Outcome::Done;
    case OutingKind::Hunt: return s.places[place].beasts ? Outcome::Vain : Outcome::Done;
    case OutingKind::Missing: return finds_them(life, company) ? Outcome::Done : Outcome::Vain;
    case OutingKind::Leaving:
        for (const Index one : all)
            leaves(life, one);
        return Outcome::Done;
    case OutingKind::Go:
    case OutingKind::Visit:
    case OutingKind::Toll:
    case OutingKind::Answer: break;
    }
    return Outcome::Done;
}

// What it gave each of them.
void reward(Life& life, const Index company, const Outing& row, const bool done)
{
    State& s = life.s;
    for (const Index i : people_of(s, company))
    {
        for (u32 n = 0; n < Limits::needs; ++n)
            if (row.meets[n] > 0)
                people::satisfy(life, s.people[i], Need(n),
                    done ? row.meets[n] : life::part(row.meets[n], measures(life).in_vain));
        if (!done)
            continue;
        // (The pay of a toll is its fee, that of a patrol the wages of its faction.)
        if (row.pay > 0 && row.kind != OutingKind::Toll && row.kind != OutingKind::Patrol)
            people::earn(life, i, row.pay);
        Past& past = s.pasts[i];
        past.outings = u16(std::min(past.outings + 1u, 0xffffu));
        past.of_outings = u8(std::min(past.of_outings + 1u, 0xffu));
    }
}

void ends_errand(Life& life, const Index company)
{
    State& s = life.s;
    const Outing& row = life.r.outings[s.companies[company].outing];
    xr_vector<Index> all = train(s, company);
    all.insert(all.begin(), company);
    xr_vector<u32> keys;
    for (const Index one : all)
        keys.push_back(s.companies[one].key);
    const Present present(s, company);
    const Outcome what = outcome(life, company, all);
    if (what == Outcome::GoesOn)
        return;
    for (size_t i = 0; i < all.size(); ++i)
        if (s.companies[all[i]].key == keys[i] && s.companies[all[i]].way == Way::Stays)
            reward(life, all[i], row, what == Outcome::Done);
    // Whoever lives elsewhere goes his own way from here.
    for (size_t i = 1; i < all.size(); ++i)
    {
        const Company& c = s.companies[all[i]];
        if (c.key != keys[i] || c.way != Way::Stays || !(c.flags & Flags::Led) ||
            (present.lasts(s) && c.home == s.companies[company].home))
            continue;
        loosen(life, all[i]);
        head_home(life, all[i]);
    }
    if (present.lasts(s))
        head_home(life, company);
}

// ---- those who do not come home -------------------------------------------------------------------------------------

[[nodiscard]] Index last_known(const Company& c)
{
    for (const Index place : {c.goal, c.place, c.came_from})
        if (place != none && place != c.home)
            return place;
    return none;
}

void is_missed(Life& life, const Absent& who)
{
    const Index vertex = who.place < life.m.places.size() ? life.m.places[who.place].vertex : none;
    const u32 entry = journal::write(life, {.kind = EntryKind::Missing, .weight = g_weights->missing,
        .place = who.place, .vertex = vertex, .who = who.who, .about = who.company, .flags = EntryFlags::Company});
    places::know(life, who.home, entry);
}

// Those who fell to the last have no company any more whose event could tell of them: it is one of their neighbours'.
[[nodiscard]] bool has_neighbour(Life& life, const Absent& who)
{
    for (const Company& c : life.s.companies)
        if (c.way != Way::Gone && c.family == none8 && c.home == who.home && c.key != who.company)
        {
            life.at(std::max(who.missed, life.s.now), EventKind::Missing, c.key);
            return true;
        }
    return false;
}

[[nodiscard]] bool fell_now(const State& s, const Serial serial)
{
    for (size_t i = s.journal.size(); i-- && s.journal[i].time == s.now;)
        if (const Entry& entry = s.journal[i]; entry.who == serial &&
            (entry.kind == EntryKind::Killed || entry.kind == EntryKind::Lost))
            return true;
    return false;
}

// Newcomers go with the guide who came to meet them.
void take_guide(Life& life, const Index company, const Index source)
{
    State& s = life.s;
    const Index goal = s.companies[company].goal;
    const u8 community = s.companies[company].community;
    Index guide = none;
    places::each_at(s, life.m, source, [&](const Index i, const Company& other) {
        if (guide == none && ours(s, i) && other.way == Way::Stays && other.community == community &&
            !(other.flags & (Flags::Led | Flags::Online | Flags::Foreign)) && sent_to(life, other, OutingKind::Guide))
            guide = i;
    });
    if (guide == none || goal == none || goal == source ||
        !frame::may_lead(life, guide, s.companies[guide].outing, goal) ||
        !depart(life, guide, {goal, s.companies[guide].outing, Urgency::Role, g_companies->guide_waits}))
        return;
    follow(life, company, guide);
    const Index leads = leader(s, s.companies[company]);
    if (const Serial who = leader_of(s, guide); leads != none && who != nobody)
        people::tie(life, leads, who, TieKind::Friend, measures(life).thanks);
    meetings::head_on(life, guide);
}
} // namespace

// ---- the record -----------------------------------------------------------------------------------------------------

Index derive(Life& life, const fact::SquadHere& here)
{
    if (here.object == 0xffff)
        return none;
    const Index company = life.row_for_company();
    if (company == none)
        return none;
    State& s = life.s;
    const Map& m = life.m;
    Company& c = s.companies[company];
    c.key = s.next_company++;
    c.object = here.object;
    c.crc = u16(here.section ^ (here.section >> 16));
    c.flags = u16(here.flags &
        (Flags::Held | Flags::Asked | Flags::Protected | Flags::Foreign | Flags::Online | Flags::Player));
    c.community = here.community;
    c.family = here.family;
    c.kind = here.kind;
    c.strength = here.strength;
    c.count = here.family != none8 ? here.count : 0;
    c.home = here.home < m.places.size() ? here.home : none;
    c.left = s.now;
    c.until = s.now + measures(life).moment;
    life.entered_company(company);

    const Index place = here.place < m.places.size() && m.places[here.place].vertex != none ? here.place : none;
    Index vertex = place != none ? m.places[place].vertex : here.vertex;
    if (vertex >= m.vertices.size())
        vertex = c.home != none ? m.places[c.home].vertex : none;
    c.way = place != none ? Way::Stays : Way::Walks;
    c.place = place;
    if (place == none)
        moved(life, company, [&](Company& one) { one.goal = here.goal < m.places.size() ? here.goal : none; });
    roads::enter(life, company, vertex);
    bind(life, company);
    if (place != none && s.generation)
        places::enter(life, company, place);
    if (ours(s, company))
        date(life, company, place != none ? EventKind::Stay : EventKind::Leg, s.now + measures(life).moment);
    return company;
}

void meet(Life& life, const Index company, const fact::SquadHere& here)
{
    State& s = life.s;
    if (company >= s.companies.size() || s.companies[company].way == Way::Gone)
        return;
    constexpr u16 told = Flags::Asked | Flags::Protected | Flags::Foreign;
    {
        Company& c = s.companies[company];
        c.flags = u16((c.flags & ~told) | (here.flags & told));
        c.kind = here.kind;
        c.strength = here.strength;
        if (here.community != none8)
            c.community = here.community;
    }
    if (s.companies[company].family != none8 && here.count && here.count != s.companies[company].count)
        count(life, company, here.count);
    if (s.companies[company].home == none && here.home < life.m.places.size())
        live_at(life, company, here.home);
    if ((s.companies[company].flags ^ here.flags) & Flags::Player)
    {
        loosen(life, company);
        Company& c = s.companies[company];
        c.flags = u16(c.flags ^ Flags::Player);
        ++c.generation;
        if (ours(s, company))
            wait(life, company, measures(life).moment);
    }
    const bool held = here.flags & Flags::Held;
    if (held || held != bool(s.companies[company].flags & Flags::Held))
        hold(life, company, held, here.goal);
    placed(life, company, here.vertex, here.flags & Flags::Online);
}

Index leader(const State& s, const Company& company)
{
    const auto worth = [&](const Index i) {
        const Person& person = s.people[i];
        return std::tuple(bool(person.marks & Marks::Leads), people::trait(person, Trait::Loyalty) > 0, person.rank,
            ~person.serial);
    };
    Index best = none;
    for (Index i = company.first; i < s.people.size(); i = s.people[i].next)
        if (s.people[i].alive() && (best == none || worth(i) > worth(best)))
            best = i;
    return best;
}

u32 fit(const Life& life, const Company& company)
{
    if (company.family != none8)
        return company.count;
    u32 sound = 0;
    for (Index i = company.first; i < life.s.people.size(); i = life.s.people[i].next)
        if (const Person& person = life.s.people[i];
            person.alive() && !person.wounded(life.s.now) && !(person.marks & Marks::Lame))
            ++sound;
    return sound;
}

s32 strength(const Life& life, const Company& company)
{
    if (company.family != none8)
    {
        const s32 weight = company.family < life.families() ? life.r.families[company.family].weight : whole;
        const s32(&grades)[3] = measures(life).grades;
        const s64 each = s64(weight) * grades[std::min<size_t>(company.strength, std::size(grades) - 1)] / whole;
        return s32(std::min<s64>(company.count * each * company.health / whole, 0x3fffffff));
    }
    s32 sum = 0;
    for (Index i = company.first; i < life.s.people.size(); i = life.s.people[i].next)
        if (const Person& person = life.s.people[i]; person.alive())
        {
            const s32 worth = measures(life).worth[std::min<u32>(person.step, Limits::steps - 1)] * person.health / 100;
            sum += person.wounded(life.s.now) ? life::part(worth, measures(life).hurt) : worth;
        }
    return sum;
}

void add(Life& life, const Index company, const Index person)
{
    State& s = life.s;
    if (company >= s.companies.size() || s.companies[company].way == Way::Gone || person >= s.people.size() ||
        !s.people[person].alive() || s.people[person].company == company)
        return;
    {
        Company& c = s.companies[company];
        Person& p = s.people[person];
        p.company = company;
        p.next = none;
        Index* link = &c.first;
        while (*link < s.people.size())
            link = &s.people[*link].next;
        *link = person;
        c.count = u8(std::min(c.count + 1u, 0xffu));
        if (c.community == none8)
            c.community = p.community;
        if (p.home == none)
            p.home = c.home;
        else if (c.home == none)
            c.home = p.home;
    }
    show_online(s, company);
    changed(life, company);
    if (s.generation && s.companies[company].way == Way::Stays && s.companies[company].place != none &&
        s.people[person].activity == none8)
        days::settle(life, person);
}

void remove(Life& life, const Index company, const Index person)
{
    State& s = life.s;
    if (company >= s.companies.size() || person >= s.people.size() || s.people[person].company != company)
        return;
    Company& c = s.companies[company];
    Person& p = s.people[person];
    Index* link = &c.first;
    while (*link < s.people.size() && *link != person)
        link = &s.people[*link].next;
    if (*link == person)
        *link = p.next;
    p.next = none;
    p.company = none;
    p.marks = u8(p.marks & ~Marks::Leads);
    c.count = u8(std::max(c.count, u8(1)) - 1);
    if (c.first == none)
    {
        if (c.family != none8)
            return;
        // Nobody is left who could come home and tell of it.
        const Absent who{c.key, p.serial, c.home, last_known(c), c.missed};
        const bool fell = c.missed && c.home != none && fell_now(s, p.serial);
        end(life, company);
        if (fell && has_neighbour(life, who))
            s.absent.push_back(who);
        return;
    }
    changed(life, company);
}

void changed(Life& life, const Index company)
{
    State& s = life.s;
    if (company >= s.companies.size() || s.companies[company].way == Way::Gone)
        return;
    choose_leader(s, company);
    bind(life, company);
    frame::restep(life, company);
    if (s.generation && s.companies[company].way == Way::Stays && s.companies[company].place != none)
        places::review(life, s.companies[company].place);
}

void end(Life& life, const Index company)
{
    State& s = life.s;
    if (company >= s.companies.size() || s.companies[company].way == Way::Gone)
        return;
    loosen_all(life, company);
    for (size_t i = 0; i < s.companies.size(); ++i)
    {
        Company& other = s.companies[i];
        if (other.way == Way::Gone || other.with != company)
            continue;
        if (other.flags & Flags::Captive)
            loosen(life, Index(i)); // there is nobody left to hold him
        else
            other.with = none;
    }
    for (const Index person : people_of(s, company))
    {
        days::rise(life, person);
        s.people[person].company = none;
        s.people[person].next = none;
    }
    s.companies[company].first = none;
    s.companies[company].count = 0;
    if (s.companies[company].place != none)
        places::leave(life, company);
    moved(life, company, [](Company& c) {
        c.goal = none;
        c.place = none;
    });
    roads::leave(life, company);

    const Company was = s.companies[company];
    std::erase_if(s.pursuits, [&](const Pursuit& pursuit) { return pursuit.company == was.key; });
    std::erase_if(s.truces, [&](const Truce& truce) { return truce.a == was.key || truce.b == was.key; });
    if (was.object < s.company_by_object.size() && s.company_by_object[was.object] == company)
        s.company_by_object[was.object] = none;
    s.routes[company] = {};
    s.known[company] = {};
    Company& c = s.companies[company];
    c = {};
    c.way = Way::Gone;
    c.generation = u8(was.generation + 1);
    // Who was to notice that others do not come back is somebody else now.
    std::erase_if(s.absent, [&](const Absent& who) { return who.home == was.home && !has_neighbour(life, who); });
}

void merge(Life& life, const Index from, const Index into)
{
    State& s = life.s;
    if (!may_unite(life, from, into))
        return;
    const Company &a = s.companies[from], &b = s.companies[into];
    if (a.way == Way::Stays && b.way == Way::Stays && a.place == b.place && a.place != none &&
        (a.place == a.home || a.place == b.home))
    {
        unite(life, from, into);
        return;
    }
    // Never on the road: they meet at the home of the others.
    if (b.home == none)
        return;
    if (a.home != b.home)
        live_at(life, from, b.home);
    s.companies[from].with = into;
}

// ---- what next ------------------------------------------------------------------------------------------------------

void next(Life& life, const Index company)
{
    next(life, std::span(&company, 1));
}

void next(Life& life, const std::span<const Index> all)
{
    State& s = life.s;
    xr_vector<Index> choose;
    for (const Index company : all)
        if (idle(s, company) && has_to_choose(life, company))
            choose.push_back(company);

    // Each looks at the same state, so it does not matter who thinks beside whom.
    xr_vector<choice::Plan> plans(choose.size());
    const auto think = [&](const size_t i) { plans[i] = choice::outing(life, choose[i]); };
    if (choose.size() >= side_by_side)
        life.team.each(choose.size(), think);
    else
        for (size_t i = 0; i < choose.size(); ++i)
            think(i);
    for (size_t i = 0; i < choose.size(); ++i)
        // (Whoever set out before it may have met it.)
        if (const Index company = choose[i]; idle(s, company) && s.companies[company].way == Way::Stays &&
            s.companies[company].place == s.companies[company].home)
            carry_out(life, company, plans[i]);

    xr_vector<Index> without_work;
    for (const Index company : all)
        if (ours(s, company) && s.companies[company].way == Way::Stays && s.companies[company].place != none)
            for (Index i = s.companies[company].first; i < s.people.size(); i = s.people[i].next)
                if (s.people[i].activity == none8)
                    without_work.push_back(i);
    days::all(life, without_work);
}

void set_out(Life& life, const Index company, const Index goal, const u8 outing, const Urgency urgency,
    const Time stays)
{
    State& s = life.s;
    if (!ours(s, company) || goal >= life.m.places.size())
        return;
    loosen(life, company);
    if (s.companies[company].family == none8)
    {
        Company& c = s.companies[company];
        c.purpose = 0;
        c.stage = 0;
        std::ranges::fill(c.reasons, Reason::Base);
    }
    const Index from = s.companies[company].place;
    if (!depart(life, company, {goal, outing, urgency, stays}))
    {
        elsewhere(life, company, goal);
        return;
    }
    if (s.companies[company].flags & Flags::Stranger && !(s.companies[company].flags & Flags::Online) &&
        s.companies[company].way == Way::Walks && from != none && s.companies[company].family == none8)
        take_guide(life, company, from);
    // (Whoever runs looks for nobody, and a caravan has to be together first: goods::dispatch.)
    if (urgency != Urgency::Danger && !sent_to(life, s.companies[company], OutingKind::Caravan))
        meetings::head_on(life, company);
}

void go_home(Life& life, const Index company)
{
    State& s = life.s;
    if (!ours(s, company))
        return;
    if (s.companies[company].family != none8)
    {
        if (const Index home = s.companies[company].home; home != none)
            set_out(life, company, home, none8, Urgency::Danger, measures(life).fright);
        return;
    }
    loosen(life, company);
    homeward(life, company, s.companies[company].afraid > s.now ? Urgency::Danger : Urgency::Need);
}

void stay(Life& life, const Index company, const Index place, const Time until)
{
    State& s = life.s;
    if (!ours(s, company) || place >= life.m.places.size() || life.m.places[place].vertex == none)
        return;
    loosen(life, company);
    if (s.companies[company].family == none8)
        free_hands(life, company);
    if (s.companies[company].way == Way::Stays && s.companies[company].place == place)
    {
        if (s.companies[company].home == place)
            s.companies[company].missed = 0;
        remain(life, company, until);
        life.intend(company, intent::Arrive{place, until});
        return;
    }
    settle_in(life, company, place, until);
    meetings::at_place(life, company, place);
}

void rest(Life& life, const Index company, const Time until)
{
    if (!ours(life.s, company))
        return;
    moved(life, company, [](Company& c) {
        c.goal = none;
        c.outing = none8;
    });
    wait(life, company, since(until, life.s.now));
}

void turn_back(Life& life, const Index company, const Index place)
{
    State& s = life.s;
    if (!ours(s, company) || s.companies[company].flags & Flags::Led)
        return;
    // Back from where it was going, or to where it lives: home.
    if (s.companies[company].family == none8 && (place == s.companies[company].goal ||
        place == s.companies[company].home || place >= life.m.places.size()))
    {
        homeward(life, company, Urgency::Danger);
        return;
    }
    if (s.companies[company].family == none8)
        free_hands(life, company);
    if (!depart(life, company, {place, none8, Urgency::Danger, measures(life).fright}))
        elsewhere(life, company, place);
}

void follow(Life& life, const Index company, const Index whom)
{
    State& s = life.s;
    if (whom >= s.companies.size() || !ours(s, company) || s.companies[company].flags & Flags::Captive)
        return;
    const Index lead = s.companies[whom].flags & Flags::Led && s.companies[whom].with < s.companies.size() ?
        s.companies[whom].with : whom;
    if (lead == company || !ours(s, lead) || s.companies[lead].family != none8 ||
        s.companies[company].family != none8 ||
        (s.companies[company].flags & Flags::Led && s.companies[company].with == lead))
        return;
    loosen(life, company);
    const Company ahead = s.companies[lead];
    const bool here = ahead.vertex != none && ahead.vertex == s.companies[company].vertex &&
        !((ahead.flags | s.companies[company].flags) & Flags::Online);
    if (!here)
    {
        // Too far to be with it: it goes by itself to where the other is or will be.
        const Index goal = ahead.way == Way::Walks ? ahead.goal : ahead.place;
        if (goal == none)
            return;
        Company& c = s.companies[company];
        c.purpose = ahead.purpose;
        c.stage = 0;
        std::ranges::copy(ahead.reasons, c.reasons);
        const u8 outing = ahead.outing != none8 ? ahead.outing : c.outing;
        const Time stays = ahead.way == Way::Walks ? ahead.until :
            ahead.until == never ? g_companies->with_others : since(ahead.until, s.now);
        if (!depart(life, company, {goal, outing, ahead.urgency, stays}))
            elsewhere(life, company, goal);
        return;
    }

    for (Company& other : s.companies)
        if (other.way != Way::Gone && other.flags & Flags::Led && other.with == company)
            other.with = lead;
    s.companies[company].flags = u16(s.companies[company].flags | Flags::Led);
    s.companies[company].with = lead;
    ++s.companies[company].generation;
    if (ahead.way == Way::Walks)
        keep_up(life, company, lead);
    else if (s.companies[company].way == Way::Stays && s.companies[company].place == ahead.place)
        s.companies[company].until = never;
    else if (ahead.place != none)
        settle_in(life, company, ahead.place, never);
}

void part(Life& life, const Index company)
{
    State& s = life.s;
    if (company >= s.companies.size() || s.companies[company].way == Way::Gone)
        return;
    if (!(s.companies[company].flags & (Flags::Led | Flags::Captive)))
    {
        s.companies[company].with = none;
        return;
    }
    loosen(life, company);
    if (ours(s, company))
        head_home(life, company);
}

void capture(Life& life, const Index company, const Index captors)
{
    State& s = life.s;
    if (!ours(s, company) || captors >= s.companies.size() || s.companies[captors].home == none)
        return;
    loosen_all(life, company);
    loosen(life, company);
    free_hands(life, company);
    Company& c = s.companies[company];
    c.flags = u16(c.flags | Flags::Captive);
    c.with = captors;
    c.purpose = s.now + measures(life).held_for;
    if (!depart(life, company, {s.companies[captors].home, none8, Urgency::Order, measures(life).held_for}))
        part(life, company);
}

void lost_home(Life& life, const Index company)
{
    State& s = life.s;
    if (company >= s.companies.size() || s.companies[company].way == Way::Gone ||
        s.companies[company].family != none8 || s.companies[company].home == none)
        return;
    const Index was = s.companies[company].home;
    live_at(life, company, none);
    s.companies[company].missed = 0;
    if (was < life.m.places.size())
        journal::write(life, {.kind = EntryKind::PlaceLost, .weight = g_weights->home_lost, .place = was,
            .vertex = life.m.places[was].vertex, .who = leader_of(s, company), .about = s.companies[company].key,
            .flags = EntryFlags::Company});
    // Whoever was on his way there looks for another one; the others do when they are done.
    if (!ours(s, company) || s.companies[company].flags & Flags::Led)
        return;
    const Company& c = s.companies[company];
    if (c.way == Way::Walks && c.goal == was && (c.flags & Flags::Home || c.outing == none8))
        homeward(life, company, Urgency::Need);
    else if (c.way == Way::Stays && c.outing == none8 && c.urgency != Urgency::Order &&
        c.until > s.now + measures(life).moment)
        remain(life, company, s.now + measures(life).moment);
}

// ---- the word of others ---------------------------------------------------------------------------------------------

void hold(Life& life, const Index company, const bool held, const Index goal)
{
    State& s = life.s;
    if (company >= s.companies.size() || s.companies[company].way == Way::Gone)
        return;
    // A captive stays one, whatever scene he is in.
    const bool captive = s.companies[company].flags & Flags::Captive;
    const u32 term = s.companies[company].purpose;
    if (held)
    {
        if (!(s.companies[company].flags & Flags::Held))
        {
            // From here on a script leads it, and nobody goes with it.
            fights::leave(life, company);
            loosen_all(life, company);
            if (!captive)
                loosen(life, company);
            free_hands(life, company);
            Company& c = s.companies[company];
            if (captive)
                c.purpose = term;
            else
                c.with = none;
            c.missed = 0;
            c.urgency = Urgency::Order;
            c.flags = u16(c.flags | Flags::Held);
            ++c.generation;
            c.to = none;
            c.until = never;
            s.routes[company] = {};
        }
        moved(life, company, [&](Company& c) {
            c.goal = goal < life.m.places.size() && goal != c.place ? goal : none;
        });
        return;
    }
    if (!(s.companies[company].flags & Flags::Held))
        return;
    s.companies[company].flags = u16(s.companies[company].flags & ~Flags::Held);
    free_hands(life, company);
    if (captive)
        s.companies[company].purpose = term;
    if (ours(s, company))
        wait(life, company, measures(life).moment);
}

void order(Life& life, const fact::Order& told)
{
    State& s = life.s;
    const Index company = s.company_of(told.squad);
    if (company == none)
        return;
    // An order takes it out of a fight nobody sees.
    if (told.place < life.m.places.size() && !(s.companies[company].flags & (Flags::Held | Flags::Player)))
        fights::leave(life, company);
    if (!ours(s, company))
        return;
    if (told.place < life.m.places.size())
    {
        if (s.companies[company].flags & Flags::Captive)
            loosen(life, company);
        const Time way = between(life, s.companies[company], s.companies[company].place, told.place);
        const Time stays = !told.hold ? g_companies->sent :
            told.until > s.now ? std::max(since(told.until, s.now + way), measures(life).moment) : never;
        set_out(life, company, told.place, none8, Urgency::Order, stays);
        return;
    }
    // Released: it does what it wants.
    if (s.companies[company].urgency != Urgency::Order || s.companies[company].outing != none8)
        return;
    if (s.companies[company].way == Way::Walks)
        go_home(life, company);
    else
    {
        free_hands(life, company);
        remain(life, company, s.now + measures(life).moment);
    }
}

void refused(Life& life, const Index company, const Index place)
{
    const State& s = life.s;
    if (!ours(s, company) || (place != none && s.companies[company].goal != place) ||
        (s.companies[company].way == Way::Stays && s.companies[company].place == place))
        return;
    loosen(life, company);
    elsewhere(life, company, place);
}

void count(Life& life, const Index pack, const u32 alive)
{
    State& s = life.s;
    if (pack >= s.companies.size() || s.companies[pack].way == Way::Gone || s.companies[pack].family == none8)
        return;
    if (alive)
        s.companies[pack].count = u8(std::min(alive, 0xffu));
    else
        end(life, pack);
}

// ---- events ---------------------------------------------------------------------------------------------------------

void leg(Life& life, const Index company)
{
    State& s = life.s;
    if (!ours(s, company) || s.companies[company].way != Way::Walks || s.companies[company].flags & Flags::Online)
        return;
    if (s.companies[company].flags & Flags::Led)
    {
        if (!together(s, s.companies[company]))
            on_its_own(life, company);
        return;
    }
    const Index to = s.companies[company].to;
    const bool goes = to != none && to != s.companies[company].vertex;
    const xr_vector<Index> others = train(s, company);
    if (goes)
    {
        roads::enter(life, company, to);
        s.companies[company].to = none;
        life.intend(company, intent::Stand{to});
        for (const Index other : others)
            keep_up(life, other, company);
    }
    else if (s.companies[company].flags & Flags::Camping)
    {
        break_camp(life, company);
        for (const Index other : others)
            break_camp(life, other);
    }
    if (s.companies[company].goal == none)
        next(life, company);
    else
        walk(life, company, goes);
}

void stage(Life& life, const Index company)
{
    State& s = life.s;
    if (!ours(s, company))
        return;
    const Company& c = s.companies[company];
    if (c.flags & Flags::Led)
    {
        if (!together(s, c))
            on_its_own(life, company);
        return;
    }
    if (c.way == Way::Walks)
    {
        // The game walks it and has not said yet that it is there.
        if (!(c.flags & Flags::Online))
            return;
        if (c.goal == none)
        {
            next(life, company);
            return;
        }
        life.intend(company, intent::Go{c.goal, c.outing});
        date(life, company, EventKind::Stay, s.now + measures(life).watched);
        return;
    }
    if (sheltered(life, c))
    {
        remain(life, company, hazards::over(life, life.m.places[c.place].level) + measures(life).parting);
        return;
    }
    if (c.family == none8 && c.outing < life.r.outings.size() && c.place != none &&
        (c.goal == none || c.goal == c.place))
        ends_errand(life, company);
    else
        next(life, company);
}

void missing(Life& life, const Index company)
{
    State& s = life.s;
    // Those who fell are missed when somebody still lives where they did.
    xr_vector<Absent> due;
    std::erase_if(s.absent, [&](const Absent& who) {
        if (who.missed > s.now)
            return false;
        due.push_back(who);
        return true;
    });
    for (const Absent& who : due)
        if (std::ranges::any_of(s.companies, [&](const Company& c) {
                return c.way != Way::Gone && c.family == none8 && c.home == who.home;
            }))
            is_missed(life, who);

    if (company >= s.companies.size() || s.companies[company].way == Way::Gone)
        return;
    Company& c = s.companies[company];
    if (!c.missed)
        return;
    if (c.home == none || c.place == c.home)
        c.missed = 0;
    else if (c.missed > s.now)
        life.at(c.missed, EventKind::Missing, c.key);
    else
    {
        c.missed = 0;
        is_missed(life, {c.key, leader_of(s, company), c.home, last_known(c), s.now});
    }
}

// ---- those the game walks -------------------------------------------------------------------------------------------

void placed(Life& life, const Index company, const Index vertex, const bool online)
{
    State& s = life.s;
    if (company >= s.companies.size() || s.companies[company].way == Way::Gone)
        return;
    const bool was = s.companies[company].flags & Flags::Online, known = vertex < life.m.vertices.size();
    u16& flags = s.companies[company].flags;
    flags = u16(online ? flags | Flags::Online : flags & ~Flags::Online);
    show_online(s, company);
    if (s.companies[company].flags & (Flags::Held | Flags::Player))
    {
        if (!known || s.companies[company].way == Way::Fights || s.companies[company].vertex == vertex)
            return;
        // (The point of the graph that is the nearest to him need not be that of the place he is at.)
        if (const Index place = s.companies[company].place; place != none && s.companies[company].way == Way::Stays &&
            roads::around(life.m, life.m.places[place].vertex, measures(life).within_place)[vertex] != ~0u)
            return;
        get_up(life, company);
        s.companies[company].way = Way::Walks;
        roads::enter(life, company, vertex);
        return;
    }
    if (s.companies[company].way == Way::Fights)
        return;
    // The game walks each squad by itself.
    if (online && !was)
    {
        loosen_all(life, company);
        if (!(s.companies[company].flags & Flags::Captive))
            loosen(life, company);
    }
    if (s.companies[company].way != Way::Walks)
        return;
    const bool elsewhere_now = known && vertex != s.companies[company].vertex && (online || was);
    if (elsewhere_now)
        roads::enter(life, company, vertex);
    if (online == was)
        return;
    Company& c = s.companies[company];
    ++c.generation;
    c.to = none;
    c.left = s.now;
    c.flags = u16(c.flags & ~Flags::Camping);
    s.routes[company] = {};
    if (c.goal == none)
        next(life, company);
    else if (!online)
        walk(life, company, false);
    else
    {
        life.intend(company, intent::Go{c.goal, c.outing});
        date(life, company, EventKind::Stay, s.now + measures(life).watched);
    }
}

void arrived(Life& life, const Index company, const Index place)
{
    State& s = life.s;
    if (company >= s.companies.size() || s.companies[company].way == Way::Gone ||
        s.companies[company].way == Way::Fights || place >= life.m.places.size() || life.m.places[place].vertex == none)
        return;
    if (s.companies[company].way == Way::Stays && s.companies[company].place == place)
        return;
    if (s.companies[company].flags & (Flags::Held | Flags::Player))
    {
        // The record alone.
        if (s.companies[company].place != none)
            get_up(life, company);
        roads::enter(life, company, life.m.places[place].vertex);
        moved(life, company, [&](Company& c) {
            c.way = Way::Stays;
            c.place = place;
            c.to = none;
            c.until = never;
            if (c.goal == place)
                c.goal = none;
        });
        places::enter(life, company, place);
        return;
    }
    if (s.companies[company].way != Way::Walks || s.companies[company].goal != place)
        return;
    if (!(s.companies[company].flags & Flags::Captive))
        loosen(life, company);
    come(life, company);
}
} // namespace life::companies
