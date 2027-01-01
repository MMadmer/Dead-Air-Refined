// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Where a company of people goes and what for (LIFE.md, 8): the frame first, then the urgency, then a weight. Nothing
// here changes the state, so many may choose side by side.

#include "stdafx.h"
#include "Systems.h"

namespace life::choice
{
namespace
{
constexpr u32 factors = u32(Reason::Habit) + 1;
constexpr u32 drawn_most = 16;

// configs\engine\life_choice.ltx
struct Choosing
{
    u32 asked_most, weighed, drawn, pressed_part, toll_road, toll_by_visit, toll_most, beside_enemies;
    s32 filled, fear_part, strangers, by_tie, missing_most, odds_counted, game_most, presses_from, night, night_used,
        by_trait, came_from, fear_counts, minds, minds_by_courage;
    Ivector2 minds_within;
    Time relieved_before, no_way;

    void Read(const Tuning::Section& in)
    {
        in(asked_most, "asked_most", 1);
        in(weighed, "weighed", 1);
        in(drawn, "drawn", 1, drawn_most);
        in(filled, "filled");
        in(fear_part, "fear_part", 1);
        in(toll_road, "toll_road");
        in(toll_by_visit, "toll_by_visit", 0, 1000);
        in(toll_most, "toll_most", 0, 1000000);
        in(strangers, "strangers", 0);
        in(by_tie, "by_tie", 0);
        in(missing_most, "missing_most", 0);
        in(odds_counted, "odds_counted", 0);
        in(game_most, "game_most", 0);
        in(pressed_part, "pressed_part", 1, 1000);
        in(presses_from, "presses_from");
        in(night, "night", 0);
        in(night_used, "night_used", 0);
        in(by_trait, "by_trait", 0, 10);
        in(came_from, "came_from", 0);
        in(fear_counts, "fear_counts", 1);
        in(minds, "minds");
        in(minds_by_courage, "minds_by_courage");
        in(minds_within, "minds_within", 0, 1000);
        read_time(in, relieved_before, "relieved_before", hour);
        read_time(in, no_way, "no_way", day);
        in(beside_enemies, "beside_enemies", 1, 1000);
    }
};
const Tuning::Table<Choosing> g_choosing{"engine_life_choosing"};

[[nodiscard]] const ChoiceMeasures& measures(const Life& life) { return life.r.measures.choice; }

[[nodiscard]] bool spared(const Life& life, const Company& company)
{
    return company.community < life.communities() && life.r.communities[company.community].spared;
}

[[nodiscard]] Index level_of(const Life& life, const Company& company)
{
    if (company.place < life.m.places.size())
        return life.m.places[company.place].level;
    return company.vertex < life.m.vertices.size() ? life.m.vertices[company.vertex].level : none;
}

[[nodiscard]] bool roofed(const Place& place) { return place.kinds & (Kinds::Shelter | Kinds::Underground); }
[[nodiscard]] bool homely(const Place& place)
{
    return place.kinds & (Kinds::Camp | Kinds::Base | Kinds::Outpost) &&
        (place.seats_of[u32(SeatKind::Bed)] || place.seats_of[u32(SeatKind::Fire)]);
}
[[nodiscard]] bool stands_open(const Life& life, const Index place)
{
    return life.m.places[place].vertex != none && !(life.s.places[place].flags & PlaceFlags::Closed);
}

// The metres from where a company is to any place: out of the table of the map, or on the road by looking around.
class Distances
{
public:
    Distances(const Life& life, const Company& company, const u32 most) :
        m_map(life.m), m_place(company.place < life.m.places.size() ? company.place : none)
    {
        if (m_place == none)
            m_around = roads::around(m_map, company.vertex, most);
    }

    [[nodiscard]] u32 to(const Index place) const
    {
        if (place == m_place)
            return 0;
        if (m_place != none)
            return m_map.metres(m_place, place);
        const Index vertex = m_map.places[place].vertex;
        return vertex < m_around.size() ? m_around[vertex] : ~0u;
    }

private:
    const Map& m_map;
    Index m_place;
    std::span<const u32> m_around;
};

struct Candidate
{
    s32 weight = 0;
    s32 by[factors]{}; // Reason
    s32 wish = whole;  // of modules
    u32 purpose = 0;
    Index goal = none;
    u8 row = none8;
};

// How much of a thousand a weight is; all its factors within their bounds.
[[nodiscard]] s32 weigh(const ChoiceMeasures& bounds, const Candidate& candidate)
{
    s64 weight = 1'000'000;
    for (const s32 factor : candidate.by)
        weight = weight * std::clamp(factor, bounds.factor_least, bounds.factor_most) / whole;
    weight = weight * candidate.wish / whole;
    return s32(std::min<s64>(weight, 0x3fffffff));
}

// Of the trait an act asks for (LIFE.md, 6).
[[nodiscard]] Trait trait_for(const OutingKind kind, bool& asks)
{
    asks = true;
    switch (kind)
    {
    case OutingKind::Trade:
    case OutingKind::Search:
    case OutingKind::Toll:
    case OutingKind::Caravan: return Trait::Greed;
    case OutingKind::Visit:
    case OutingKind::Guide:
    case OutingKind::Answer: return Trait::Company;
    case OutingKind::Patrol:
    case OutingKind::Relief:
    case OutingKind::Study: return Trait::Diligence;
    case OutingKind::Hunt:
    case OutingKind::Raid: return Trait::Courage;
    case OutingKind::Missing: return Trait::Loyalty;
    case OutingKind::Go:
    case OutingKind::Leaving: break;
    }
    asks = false;
    return Trait::Courage;
}

// A company at the moment it chooses.
class Mind
{
public:
    Mind(const Life& life, const Index company, const Index without) :
        m_life(life), m_company(life.s.companies[company]), m_index(company), m_without(without),
        m_dice(life.peek(m_company)), m_leads(companies::leader(life.s, m_company))
    {
        u32 heads = 0;
        for (Index i = m_company.first; i < life.s.people.size(); i = life.s.people[i].next)
        {
            ++heads;
            for (u32 n = 0; n < Limits::needs; ++n)
            {
                const s32 has = people::need(life, life.s.people[i], Need(n), life.s.now);
                m_needs[n] += has;
                m_pressed[n] += has >= whole;
            }
        }
        for (u32 n = 0; n < Limits::needs; ++n)
        {
            m_needs[n] /= s32(std::max(heads, 1u));
            m_presses[n] = g_choosing->pressed_part * m_pressed[n] >= std::max(heads, 1u);
        }
        m_household = m_company.flags & Flags::Household ||
            (m_leads != none && life.s.people[m_leads].freedom >= Freedom::Household);
        m_wished = std::ranges::any_of(life.s.wishes, [this](const Wish& wish) { return meant(wish); });
    }

    [[nodiscard]] Plan choose()
    {
        const State& s = m_life.s;
        if (m_leads == none || m_company.community >= m_life.communities() || m_company.place >= s.places.size())
            return {};
        if (const Index level = level_of(m_life, m_company);
            !spared(m_life, m_company) && hazards::raging(m_life, level))
            return flight(level);
        // Whoever was frightened keeps to his fire, and a household lets go only whom it can spare.
        if (m_company.afraid > s.now || (m_household && places::garrison(m_life, m_company.place, m_index) <
            places::least_garrison(m_life, m_company.place)))
            return {};

        u32 rota = 0, pressing = 0, wished = 0;
        for (u32 i = 0; i < std::min<size_t>(m_life.r.outings.size(), Limits::outings); ++i)
        {
            const Outing& row = m_life.r.outings[i];
            if (!(row.hours >> hour_of(s.now) & 1) || !by_itself(row, u8(i)) || liking(u8(i)) <= 0 ||
                !frame::may(m_life, m_index, u8(i)))
                continue;
            u32& these = row.kind == OutingKind::Relief ? rota : presses(row) ? pressing : wished;
            these |= 1u << i;
        }
        if (const Plan plan = best_of(rota, Urgency::Rota); plan.goal != none)
            return plan;
        if (const Plan plan = best_of(pressing, m_household ? Urgency::Rota : Urgency::Need); plan.goal != none)
            return plan;
        if (wished && !m_dice.chance(leaves()))
            return {};
        if (const Plan plan = best_of(wished, m_household ? Urgency::Rota : Urgency::Wish); plan.goal != none)
            return plan;
        Plan nothing;
        nothing.purpose = 1;
        return nothing;
    }

private:
    const Life& m_life;
    const Company& m_company;
    Index m_index, m_without;
    Dice m_dice;
    Index m_leads;
    s32 m_needs[Limits::needs]{}; // the mean of all
    u32 m_pressed[Limits::needs]{};
    bool m_presses[Limits::needs]{};
    bool m_household = false;
    bool m_wished = false; // somebody wishes something of them

    [[nodiscard]] const Person& leads() const { return m_life.s.people[m_leads]; }

    [[nodiscard]] Plan flight(const Index level) const
    {
        if (roofed(m_life.m.places[m_company.place]))
            return {};
        const Time stay = since(hazards::over(m_life, level), m_life.s.now) + measures(m_life).parting;
        const Index goal = shelter(m_life, m_index, stay);
        if (goal == none || goal == m_company.place)
            return {};
        return {.goal = goal, .urgency = Urgency::Danger, .stay = stay};
    }

    // What a company begins of its own accord. A row without a weight waits for an order; the rota of a household sends
    // to its outposts, and whose trade it is to lead newcomers goes to meet them.
    [[nodiscard]] bool by_itself(const Outing& row, const u8 index) const
    {
        switch (row.kind)
        {
        case OutingKind::Caravan:
        case OutingKind::Raid:
        case OutingKind::Answer: return false;
        case OutingKind::Relief: return m_household;
        case OutingKind::Guide: return liking(index) > whole;
        default: return row.weight > 0;
        }
    }

    // What his calling says of such an outing; whoever serves others does not go out at all.
    [[nodiscard]] s32 liking(const u8 index) const
    {
        const u8 calling = leads().calling;
        if (calling >= m_life.r.callings.size())
            return whole;
        const Calling& row = m_life.r.callings[calling];
        return row.service ? 0 : row.outings[index];
    }

    // Whoever is hungry or tired where there is a fire or a bed eats and sleeps there: that sends nobody on his way.
    [[nodiscard]] bool presses(const Outing& row) const
    {
        const bool met_here = homely(m_life.m.places[m_company.place]);
        for (u32 n = 0; n < Limits::needs; ++n)
            if (m_presses[n] && row.meets[n] >= g_choosing->presses_from &&
                !(met_here && (Need(n) == Need::Rest || Need(n) == Need::Food)))
                return true;
        return false;
    }

    // How likely he is to leave at this hour of his day (LIFE.md, 10).
    [[nodiscard]] s32 leaves() const
    {
        const Rules& r = m_life.r;
        if (r.days.empty())
            return whole;
        const Person& person = leads();
        u8 table = person.calling < r.callings.size() ? r.callings[person.calling].day : none8;
        if (table >= r.days.size())
            table = r.communities[m_company.community].day;
        const s64 second = (s64(second_of_day(m_life.s.now)) - s64(person.shift) * Person::shift_unit + day) % s64(day);
        return r.days[table < r.days.size() ? table : 0].at(u32(second) / hour).outing;
    }

    // ---- what there is to do somewhere: 0 nothing, whole as the row says -------------------------------------------

    [[nodiscard]] s32 lure(const OutingKind kind, const Index place) const
    {
        const State& s = m_life.s;
        const PlaceState& state = s.places[place];
        const u8 community = m_company.community;
        switch (kind)
        {
        case OutingKind::Go: return whole;
        case OutingKind::Trade:
            return goods::store_at(s, place) != ~0u && places::friendly(m_life, community, place) ? whole : 0;
        case OutingKind::Visit: return state.stay > state.beasts ? company_there(place) : 0;
        case OutingKind::Search:
        case OutingKind::Study: return filled_lately() ? g_choosing->filled : whole;
        case OutingKind::Patrol:
            return state.owner == community || m_life.r.communities[community].council == Council::Contract ?
                whole + read::fear(s, m_life.r, place, s.now) / g_choosing->fear_part : 0;
        case OutingKind::Guide:
        case OutingKind::Leaving:
        {
            const Place& way_out = m_life.m.places[place];
            const bool theirs = !way_out.sources || way_out.sources & community_bit(community);
            return way_out.kinds & Kinds::Source && theirs ? whole : 0;
        }
        case OutingKind::Relief: return state.owner == community && !state.coming && wants_relief(place) ? whole : 0;
        case OutingKind::Hunt: return state.beasts ? quarry(place) : 0;
        case OutingKind::Toll: // A road many use.
            return s32(
                std::min(g_choosing->toll_road + state.visits * g_choosing->toll_by_visit, g_choosing->toll_most));
        case OutingKind::Missing: // by the board of his home, not by the map
        case OutingKind::Caravan:
        case OutingKind::Raid:
        case OutingKind::Answer: break;
        }
        return 0;
    }

    // Somebody to sit with, a friend above all.
    [[nodiscard]] s32 company_there(const Index place) const
    {
        const State& s = m_life.s;
        s32 most = 0;
        places::each_at(s, m_life.m, place, [&](Index, const Company& other) {
            if (other.family != none8 || other.way != Way::Stays || other.community >= m_life.communities() ||
                !m_life.r.communities[other.community].speaks || frame::hostile(m_life, m_company, other))
                return;
            most = std::max(most, g_choosing->strangers);
            for (Index i = other.first; i < s.people.size(); i = s.people[i].next)
                most = std::max(most, whole + g_choosing->by_tie * read::tie(s, m_leads, s.people[i].serial));
        });
        return most;
    }

    [[nodiscard]] bool filled_lately() const
    {
        const State& s = m_life.s;
        for (size_t i = 0; i < s.hazards.size() && i < m_life.r.hazards.size(); ++i)
            if (m_life.r.hazards[i].fills_fields && s.hazards[i].last &&
                since(s.now, s.hazards[i].last) < measures(m_life).fields_full)
                return true;
        return false;
    }

    // Nobody keeps it, or the watch there is about to end.
    [[nodiscard]] bool wants_relief(const Index place) const
    {
        const State& s = m_life.s;
        if (places::garrison(m_life, place) < places::least_garrison(m_life, place))
            return true;
        const u32 metres = m_life.m.metres(m_company.place, place);
        const Time comes = s.now + (metres == ~0u ? g_choosing->no_way : roads::travel(m_life, m_company, metres));
        bool ends = false;
        places::each_at(s, m_life.m, place, [&](Index, const Company& other) {
            const bool watches = other.outing < m_life.r.outings.size() &&
                m_life.r.outings[other.outing].kind == OutingKind::Relief;
            ends = ends || (watches && other.community == m_company.community && other.way == Way::Stays &&
                other.until <= comes + g_choosing->relieved_before);
        });
        return ends;
    }

    // The packs of a lair as game: the last of their kind are left alone, those of a story too.
    [[nodiscard]] s32 quarry(const Index place) const
    {
        if (beasts::last_nest(m_life, place))
            return 0;
        s64 theirs = 0;
        places::each_at(m_life.s, m_life.m, place, [&](Index, const Company& pack) {
            if (pack.family != none8 && !(pack.flags & (Flags::Protected | Flags::Held | Flags::Player)))
                theirs += companies::strength(m_life, pack);
        });
        if (theirs <= 0)
            return 0;
        const s32 odds = s32(std::min<s64>(s64(companies::strength(m_life, m_company)) * whole / theirs,
            g_choosing->odds_counted));
        return odds < measures(m_life).clearly_enough ? 0 : std::min(odds, g_choosing->game_most);
    }

    // ---- the weight ------------------------------------------------------------------------------------------------

    // Whether the place has a mark for them. A lair, a passage or an outpost of theirs is told by what it is.
    [[nodiscard]] s32 mark(const OutingKind kind, const Index place) const
    {
        const s32 has = m_life.m.mark(place, m_company.community);
        const bool strict = kind == OutingKind::Go || kind == OutingKind::Visit || kind == OutingKind::Search ||
            kind == OutingKind::Study || kind == OutingKind::Toll;
        return strict && m_life.s.places[place].owner != m_company.community ? has : std::max(has, 1);
    }

    [[nodiscard]] bool meant(const Wish& wish) const
    {
        return wish.until > m_life.s.now &&
            (wish.company ? wish.company == m_company.key :
                            wish.community == none8 || wish.community == m_company.community);
    }

    // Of several wishes the strongest for it and the strongest against it count, so their order does not.
    [[nodiscard]] s32 wished(const u8 index, const Index place) const
    {
        s32 more = whole, less = whole;
        for (const Wish& wish : m_life.s.wishes)
            if (meant(wish) && (wish.outing == none8 || wish.outing == index) &&
                (wish.place == none || wish.place == place))
            {
                const s32 weight = std::clamp(wish.weight, g_bounds->wish.x, g_bounds->wish.y);
                more = std::max(more, weight);
                less = std::min(less, weight);
            }
        return part(more, less);
    }

    void offer(xr_vector<Candidate>& all, const u8 index, const Index place, const s32 lured, const u32 purpose) const
    {
        const State& s = m_life.s;
        const Rules& r = m_life.r;
        const Outing& row = r.outings[index];
        const PlaceState& state = s.places[place];
        const u32 metres = m_life.m.metres(m_company.place, place);
        const s32 marked = mark(row.kind, place);
        if (metres == ~0u || !marked || lured <= 0)
            return;
        const s32 rooms = m_life.m.places[place].room;
        const s32 there = std::max(s32(state.stay) + state.coming - state.beasts, 0);
        const bool takes_room = crowds(row.kind);
        if (takes_room && there >= rooms)
            return;

        const Time way = roads::travel(m_life, m_company, metres), comes = s.now + way;
        const Person& person = leads();
        Candidate& one = all.emplace_back();
        std::ranges::fill(one.by, whole);
        const auto by = [&](const Reason reason) -> s32& { return one.by[u32(reason)]; };
        by(Reason::Base) = part(part(row.weight > 0 ? row.weight : whole, liking(index)), lured);
        by(Reason::Mark) = marked * whole;
        s32 need = -1;
        for (u32 n = 0; n < Limits::needs; ++n)
            if (row.meets[n] > 0)
                need = std::max(need, part(m_needs[n], std::min(row.meets[n], whole)));
        if (need >= 0)
            by(Reason::Need) = s32(pull_of(need));
        if (measures(m_life).night(comes) && row.kind != OutingKind::Visit && row.kind != OutingKind::Relief)
            by(Reason::Hour) = r.steps[std::min<u32>(m_company.step, Limits::steps - 1)].night_road ?
                g_choosing->night_used : g_choosing->night;
        bool asks = false;
        if (const Trait trait = trait_for(row.kind, asks); asks)
            by(Reason::Character) = whole + g_choosing->by_trait * people::trait(person, trait);
        if (const u8 dream = s.pasts[m_leads].dream; dream < r.dreams.size())
            by(Reason::Dream) = r.dreams[dream].outings[index];
        const u64 half_way = measures(m_life).half_way;
        by(Reason::Road) = s32(whole * half_way / (half_way + way));
        if (takes_room)
            by(Reason::Room) = whole * (rooms - there) / rooms;
        if (place == m_company.came_from)
            by(Reason::Fresh) = g_choosing->came_from;
        if (index == m_company.outing)
            by(Reason::Habit) = r.limit.habit;
        if (m_wished)
            one.wish = wished(index, place);
        one.weight = weigh(measures(m_life), one);
        one.purpose = purpose;
        one.goal = place;
        one.row = index;
    }

    // What this company has heard of the way and the place, bent by courage: never above whole.
    [[nodiscard]] s32 risk(const Index place) const
    {
        const State& s = m_life.s;
        const s32 heard = roads::danger(m_life, s.known[m_index], m_life.m.places[place].level, place) +
            read::fear(s, m_life.r, place, s.now) / g_choosing->fear_counts;
        const s32 minds = std::clamp(
            g_choosing->minds - g_choosing->minds_by_courage * people::trait(leads(), Trait::Courage),
            g_choosing->minds_within.x, g_choosing->minds_within.y);
        return whole - part(std::min(heard, whole), minds);
    }

    // People of the same home, or somebody he cares for, who did not come back and for whom nobody has set out yet.
    void look_for_missing(xr_vector<Candidate>& all, const u8 index) const
    {
        const State& s = m_life.s;
        if (m_company.home >= s.places.size())
            return;
        for (const u32 number : s.places[m_company.home].board)
        {
            const Entry* told = number ? s.entry(number) : nullptr;
            if (!told || told->kind != EntryKind::Missing || !(told->flags & EntryFlags::Company) ||
                told->about == m_company.key || told->place >= s.places.size() || told->place == m_company.place ||
                told->place == m_without || since(s.now, told->time) > measures(m_life).looked_for)
                continue;
            const u32 whom = told->about;
            if (const Index lost = s.company_keyed(whom);
                lost != none && s.companies[lost].place == s.companies[lost].home)
                continue;
            const bool found = std::ranges::any_of(s.journal, [&](const Entry& entry) {
                return entry.kind == EntryKind::FoundDead && entry.flags & EntryFlags::Company && entry.about == whom;
            });
            const bool sought = std::ranges::any_of(s.companies, [&](const Company& other) {
                return other.way != Way::Gone && other.purpose == whom && other.outing < m_life.r.outings.size() &&
                    m_life.r.outings[other.outing].kind == OutingKind::Missing;
            });
            // (Whoever the player has promised to look for is his to find.)
            const bool promised = std::ranges::any_of(s.offers, [&](const Offer& offer) {
                return offer.kind == OfferKind::Missing && offer.about == whom && offer.taken && !offer.over;
            });
            if (found || sought || promised)
                continue;
            const s32 dear = std::clamp(whole + g_choosing->by_tie * read::tie(s, m_leads, told->who), 0,
                g_choosing->missing_most);
            offer(all, index, told->place, dear, whom);
        }
    }

    [[nodiscard]] Plan best_of(const u32 rows, const Urgency urgency)
    {
        if (!rows)
            return {};
        const State& s = m_life.s;
        const Map& m = m_life.m;
        thread_local xr_vector<Candidate> all;
        all.clear();
        for (u32 i = 0; i < Limits::outings; ++i)
        {
            if (!(rows >> i & 1))
                continue;
            const Outing& row = m_life.r.outings[i];
            if (row.kind == OutingKind::Missing)
            {
                look_for_missing(all, u8(i));
                continue;
            }
            for (size_t p = 0; p < m.places.size(); ++p)
            {
                const Index place = Index(p);
                if ((row.goal && !(m.places[p].kinds & row.goal)) || place == m_company.place || place == m_without ||
                    m.places[p].vertex == none || s.places[p].flags & (PlaceFlags::Closed | PlaceFlags::Claimed) ||
                    !mark(row.kind, place))
                    continue;
                if (const s32 lured = lure(row.kind, place); lured > 0)
                    offer(all, u8(i), place, lured, 0);
            }
        }

        // The frame and what they know of the danger cost most, so they are asked of the best alone. Danger only takes
        // away: whoever comes after the first that is too light without it is too light with it.
        std::ranges::sort(all, [](const Candidate& a, const Candidate& b) {
            return std::tie(b.weight, a.row, a.goal, a.purpose) < std::tie(a.weight, b.row, b.goal, b.purpose);
        });
        xr_vector<Candidate> kept;
        const s32 near_best = m_life.r.limit.near_best;
        s32 best = 0;
        u32 asked = 0;
        for (const Candidate& candidate : all)
        {
            if (kept.size() == g_choosing->weighed || candidate.weight <= 0 ||
                candidate.weight < part(best, near_best) || ++asked > g_choosing->asked_most)
                break;
            if (!frame::may(m_life, m_index, candidate.row, candidate.goal))
                continue;
            Candidate& one = kept.emplace_back(candidate);
            one.by[u32(Reason::Risk)] = risk(one.goal);
            one.weight = weigh(measures(m_life), one);
            best = std::max(best, one.weight);
        }
        if (best <= 0)
            return {};
        std::erase_if(kept, [&](const Candidate& one) { return one.weight < part(best, near_best); });
        std::ranges::sort(kept, [](const Candidate& a, const Candidate& b) {
            return std::tie(b.weight, a.row, a.goal, a.purpose) < std::tie(a.weight, b.row, b.goal, b.purpose);
        });
        s32 weights[drawn_most]{};
        const u32 among = u32(std::min<size_t>(kept.size(), g_choosing->drawn));
        for (u32 i = 0; i < among; ++i)
            weights[i] = kept[i].weight;
        const Candidate& taken = kept[std::min(m_dice.among({weights, among}), among - 1)];

        const Outing& row = m_life.r.outings[taken.row];
        Plan plan{.outing = taken.row, .goal = taken.goal, .urgency = urgency, .purpose = taken.purpose};
        plan.stay = Time(m_dice.between(s32(row.stay_least), s32(std::max(row.stay_least, row.stay_most))));
        u32 told = 0;
        for (Reason& reason : plan.reasons)
        {
            u32 most = factors;
            for (u32 i = 0; i < factors; ++i)
                if (!(told >> i & 1) && (most == factors || taken.by[i] > taken.by[most]))
                    most = i;
            told |= 1u << most;
            reason = Reason(most);
        }
        return plan;
    }
};
} // namespace

Plan outing(const Life& life, const Index company, const Index without)
{
    const State& s = life.s;
    if (company >= s.companies.size() || s.companies[company].way == Way::Gone || s.companies[company].family != none8)
        return {};
    return Mind(life, company, without).choose();
}

bool room(const Life& life, const Index company, const Index place)
{
    if (place >= life.m.places.size())
        return false;
    const Company& c = life.s.companies[company];
    if (c.place == place || c.home == place)
        return true;
    const PlaceState& state = life.s.places[place];
    const s32 own = c.goal == place ? 1 : 0;
    return state.stay - state.beasts + state.coming < life.m.places[place].room + own;
}

bool crowds(const OutingKind kind)
{
    switch (kind)
    {
    case OutingKind::Go:
    case OutingKind::Trade:
    case OutingKind::Visit:
    case OutingKind::Search:
    case OutingKind::Study:
    case OutingKind::Toll: return true;
    default: return false;
    }
}

Index home(const Life& life, const Index company)
{
    const State& s = life.s;
    const Map& m = life.m;
    const Company& c = s.companies[company];
    xr_vector<u16> lives(m.places.size());
    for (size_t i = 0; i < s.companies.size(); ++i)
        if (s.companies[i].way != Way::Gone && i != company && s.companies[i].home < lives.size())
            ++lives[s.companies[i].home];

    const Distances distances(life, c, ~0u);
    const s32 bears = life.r.steps[std::min<u32>(c.step, Limits::steps - 1)].alone;
    Index best = none, any = none;
    u64 best_way = ~0ull, any_way = ~0ull;
    for (size_t i = 0; i < m.places.size(); ++i)
    {
        const Index place = Index(i);
        const Place& where = m.places[i];
        if (!homely(where) || !stands_open(life, place) || !places::friendly(life, c.community, place))
            continue;
        const u32 metres = distances.to(place);
        if (metres == ~0u)
            continue;
        const bool known = m.mark(place, c.community) || s.places[i].owner == c.community;
        const u64 way = u64(metres) + (known ? 0 : measures(life).unloved);
        if (way < any_way)
        {
            any = place;
            any_way = way;
        }
        const bool too_hard = where.level < m.levels.size() && m.levels[where.level].hardness > bears &&
            place != c.place;
        if (way < best_way && lives[i] < std::max<u32>(where.room, 1) && !too_hard)
        {
            best = place;
            best_way = way;
        }
    }
    return best != none ? best : any;
}

Index shelter(const Life& life, const Index company, const Time within)
{
    const Company& c = life.s.companies[company];
    const Map& m = life.m;
    const u32 reach = u32(std::min<u64>(u64(within) * u32(std::max(roads::pace(life, c), 1)) / whole, 0xfffffffe));
    const Distances distances(life, c, reach);
    Index best = none;
    u64 best_way = ~0ull;
    for (size_t i = 0; i < m.places.size(); ++i)
    {
        const Index place = Index(i);
        if (!roofed(m.places[i]) || !stands_open(life, place) || !room(life, company, place))
            continue;
        const u32 metres = distances.to(place);
        if (metres > reach)
            continue;
        // Under one roof with an enemy only when there is no other.
        const u64 way =
            places::friendly(life, c.community, place) ? metres : u64(metres) * g_choosing->beside_enemies + 1;
        if (way < best_way)
        {
            best = place;
            best_way = way;
        }
    }
    return best;
}

Index camp(const Life& life, const Index company)
{
    const Company& c = life.s.companies[company];
    const Map& m = life.m;
    const Distances distances(life, c, measures(life).camp_within);
    Index best = none;
    u32 best_way = ~0u;
    for (size_t i = 0; i < m.places.size(); ++i)
    {
        const Index place = Index(i);
        if (!homely(m.places[i]) || !stands_open(life, place) || !places::friendly(life, c.community, place))
            continue;
        const u32 metres = distances.to(place);
        if (metres > measures(life).camp_within || metres >= best_way || !room(life, company, place) ||
            read::fear(life.s, life.r, place, life.s.now) >= measures(life).frightful)
            continue;
        best = place;
        best_way = metres;
    }
    return best;
}
} // namespace life::choice
