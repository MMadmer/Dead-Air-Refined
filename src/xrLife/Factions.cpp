// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Factions (LIFE.md, 13): who comes to the Zone, what a council orders, war within bounds, tension and relations.

#include "stdafx.h"
#include "Systems.h"

#include <array>

namespace life::factions
{
namespace
{
[[nodiscard]] const FactionMeasures& measures(const Life& life) { return life.r.measures.factions; }

constexpr u16 not_free = Flags::Held | Flags::Asked | Flags::Foreign | Flags::Player | Flags::Led | Flags::Hides |
    Flags::Resident | Flags::Protected | Flags::Stranger | Flags::Camping | Flags::Awaits | Flags::Captive;
constexpr u16 inhabited = Kinds::Base | Kinds::Camp | Kinds::Outpost;

// ---- who is who -----------------------------------------------------------------------------------------------------

[[nodiscard]] u32 living(const Life& life, const u8 community) { return life.s.populations[community].alive; }

[[nodiscard]] u32 count_living(const Life& life, const u8 community)
{
    return u32(std::ranges::count_if(life.s.people,
        [&](const Person& person) { return person.alive() && person.community == community; }));
}

// configs\engine\life_factions.ltx
struct Wars
{
    s32 drift_days, drift_part, base, outpost, camp, with_source, was_theirs, danger_most, content, march,
        march_least, beaten, losses_part, spirit_least;
    Ivector2 land, storm, raid;
    u32 rings, way_halves, near_part, evening_from, evening;
    Time after_choice, after_defeat, musters, waits, kept_for;

    void Read(const Tuning::Section& in)
    {
        in(drift_days, "drift_days", 1);
        in(drift_part, "drift_part", 1);
        in(base, "base", 0);
        in(outpost, "outpost", 0);
        in(camp, "camp", 0);
        in(with_source, "with_source", 0);
        in(was_theirs, "was_theirs", 0);
        in(land, "land", 0, 1000000);
        in(rings, "rings", 1, 100);
        in(way_halves, "way_halves", 1, 1000);
        in(danger_most, "danger_most", 0, 1000);
        in(content, "content", 1);
        in(march, "march", 0, 1000);
        in(march_least, "march_least", 0);
        in(near_part, "near_part", 1);
        in(storm, "storm", 0, 1000);
        in(raid, "raid", 0, 1000);
        in(evening_from, "evening_from", 0, 23);
        in(evening, "evening", 0, 23);
        read_time(in, after_choice, "after_choice", hour);
        read_time(in, after_defeat, "after_defeat", hour);
        read_time(in, musters, "musters", hour);
        read_time(in, waits, "waits", hour);
        read_time(in, kept_for, "kept_for", hour);
        in(beaten, "beaten", 0);
        in(losses_part, "losses_part", 1);
        in(spirit_least, "spirit_least");
    }
};
const Tuning::Table<Wars> g_wars{"engine_life_wars"};

struct Posts
{
    u8 settlers;
    Time left_alone, guide_waits;
    s32 fear_most, theirs_weight, outpost_weight, to_own_empty, to_own, parties_few, times_fewest, due_most;
    u32 way_counted, kept_part;
    s64 for_each, people_counted;

    void Read(const Tuning::Section& in)
    {
        in(settlers, "settlers", 0);
        read_time(in, left_alone, "left_alone", day);
        in(fear_most, "fear_most");
        in(theirs_weight, "theirs_weight", 0, 1000);
        in(outpost_weight, "outpost_weight", 0, 1000);
        in(way_counted, "way_counted", 0, 1000000);
        in(for_each, "for_each", 0);
        in(people_counted, "people_counted", 0);
        in(kept_part, "kept_part", 1);
        read_time(in, guide_waits, "guide_waits", hour);
        in(to_own_empty, "to_own_empty", 0, 1000);
        in(to_own, "to_own", 0, 1000);
        in(parties_few, "parties_few", 0, 1000);
        in(times_fewest, "times_fewest", 0, 1000);
        in(due_most, "due_most", 0);
    }
};
const Tuning::Table<Posts> g_posts{"engine_life_posts"};

// Who speaks for a community: one who leads by his calling, else the highest in rank.
[[nodiscard]] Serial head(const Life& life, const u8 community)
{
    Serial who = nobody;
    u32 most = 0;
    for (const Person& person : life.s.people)
    {
        if (!person.alive() || person.community != community)
            continue;
        const bool leads = person.calling < life.r.callings.size() && life.r.callings[person.calling].leads;
        const u32 weight = 1 + person.rank + (leads ? 0x10000u : 0u);
        if (weight <= most)
            continue;
        most = weight;
        who = person.serial;
    }
    return who;
}

[[nodiscard]] bool outpost(const Place& place)
{
    return (place.kinds & Kinds::Outpost) && !(place.kinds & Kinds::Base);
}

[[nodiscard]] u32 reach_of_march(const Life& life)
{
    return u32(std::max(part(g_wars->march * hour, life.r.limit.pace), g_wars->march_least));
}

struct Near
{
    Index place = none;
    u32 metres = ~0u;
};

// The nearest place a community holds and people live at.
[[nodiscard]] Near nearest_own(const Life& life, const u8 community, const Index to, const u16 kinds = inhabited,
    const u16 but = 0)
{
    Near nearest;
    for (size_t i = 0; i < life.m.places.size(); ++i)
    {
        if (life.s.places[i].owner != community || Index(i) == to || !(life.m.places[i].kinds & kinds) ||
            life.m.places[i].kinds & but)
            continue;
        if (const u32 metres = life.m.metres(Index(i), to); metres < nearest.metres)
            nearest = {Index(i), metres};
    }
    return nearest;
}

// Companies that live at each place, those among them who are still to be born; `community` none8: of everybody.
[[nodiscard]] xr_vector<u16> homes(const Life& life, const u8 community)
{
    xr_vector<u16> count(life.m.places.size());
    for (const Company& company : life.s.companies)
        if (company.way != Way::Gone && company.home < count.size() &&
            (community == none8 || company.community == community))
            ++count[company.home];
    for (const Birth& birth : life.s.births)
        if (birth.place < count.size() && (community == none8 || birth.community == community))
            ++count[birth.place];
    return count;
}

// ---- who can be sent ------------------------------------------------------------------------------------------------

[[nodiscard]] bool idle(const Life& life, const Company& company)
{
    return company.way == Way::Stays && company.family == none8 && company.community < life.communities() &&
        company.count && company.place < life.m.places.size() && !(company.flags & not_free) &&
        company.afraid <= life.s.now && (company.outing == none8 || company.urgency >= Urgency::Need) &&
        companies::fit(life, company);
}

// Of whom a place can spare, several asked one after another: its garrison stays what it has to be.
class Roster
{
    const Life& m_life;
    xr_vector<u16> m_taken;

public:
    explicit Roster(const Life& life) : m_life(life), m_taken(life.m.places.size()) {}

    [[nodiscard]] bool spares(const Company& company) const
    {
        const Index place = company.place;
        return m_life.s.places[place].owner != company.community || places::garrison(m_life, place) >=
            places::least_garrison(m_life, place) + m_taken[place] + company.count;
    }
    void take(const Company& company) { m_taken[company.place] = u16(m_taken[company.place] + company.count); }
};

// The nearest free company the frame lets do it.
[[nodiscard]] Index nearest_free(const Life& life, const u8 community, const u8 outing, const Index place,
    const u32 within)
{
    const Roster roster(life);
    Index best = none;
    u32 least = ~0u;
    for (size_t i = 0; i < life.s.companies.size(); ++i)
    {
        const Company& company = life.s.companies[i];
        if (company.community != community || !idle(life, company) || company.place == place || !roster.spares(company))
            continue;
        const u32 metres = life.m.metres(company.place, place);
        if (metres >= least || metres > within || !frame::may(life, Index(i), outing, place))
            continue;
        least = metres;
        best = Index(i);
    }
    return best;
}

bool send(Life& life, const Index company, const Index goal, const u8 outing, const Urgency urgency, const Time stays,
    const u32 purpose)
{
    const u32 key = life.s.companies[company].key;
    companies::set_out(life, company, goal, outing, urgency, stays);
    Company& sent = life.s.companies[company];
    if (sent.key != key || sent.way == Way::Gone || sent.outing != outing)
        return false;
    sent.purpose = purpose;
    return true;
}

// They live there from now on.
void rehome(Life& life, const Index company, const Index place)
{
    State& s = life.s;
    Company& c = s.companies[company];
    const Index was = c.home;
    c.home = place;
    if (!(life.m.places[place].kinds & Kinds::Base))
        c.flags = u16(c.flags & ~Flags::Household);
    for (Index i = c.first; i != none; i = s.people[i].next)
        if (Person& person = s.people[i]; person.home == was && person.freedom < Freedom::Tethered)
            person.home = place;
}

// Who could live at another place: those who are near, and never the last who live where they do now.
[[nodiscard]] Index settler(const Life& life, const u8 community, const Index place)
{
    const Index level = life.m.places[place].level;
    const u32 hardness = level < life.m.levels.size() ? life.m.levels[level].hardness : 0;
    const xr_vector<u16> live = homes(life, community);
    const Roster roster(life);
    Index best = none;
    u32 least = reach_of_march(life) / g_wars->near_part;
    for (size_t i = 0; i < life.s.companies.size(); ++i)
    {
        const Company& company = life.s.companies[i];
        if (company.community != community || !idle(life, company) || company.count < g_posts->settlers ||
            company.home == place || !roster.spares(company) ||
            life.r.steps[std::min(u32(company.step), Limits::steps - 1)].alone < hardness ||
            (company.home < live.size() && life.s.places[company.home].owner == community && live[company.home] < 2))
            continue;
        if (const u32 metres = life.m.metres(company.place, place); metres < least)
        {
            least = metres;
            best = Index(i);
        }
    }
    return best;
}

// ---- tension and relations ------------------------------------------------------------------------------------------

[[nodiscard]] Relation& row(State& s, const u32 communities, const u8 a, const u8 b)
{
    return s.relations[size_t(a) * communities + b];
}

void agitate(Life& life, const u8 a, const u8 b, const s32 step)
{
    Relation& pair = row(life.s, life.communities(), a, b);
    const s32 rate = std::max(-life.r.limit.tension_day, 0);
    const s64 cooled = s64(rate) * since(life.s.now, pair.at) / day;
    const s32 value = tension(life, a, b);
    // Whole steps alone are taken off; the time that is left over counts at the next look.
    pair.at = rate && pair.tension - cooled == value ? pair.at + Time(cooled * day / rate) : life.s.now;
    pair.tension = s16(std::clamp(value + step, 0, whole));
    pair.peak = std::max(pair.peak, pair.tension);
}

// One side of a pair. The life moves it slowly and within the bounds of its row; the border between enemies and the
// rest is that of the data.
void shift(Life& life, const u8 from, const u8 to, const s32 change)
{
    const Pair& bounds = life.r.pair(from, to);
    Relation& pair = row(life.s, life.communities(), from, to);
    const u16 today = u16(day_of(life.s.now));
    const s32 passed = today > pair.drifted_on ? std::min(today - pair.drifted_on, g_wars->drift_days) : 0;
    const s32 bound = measures(life).drift_bound, falls = passed * (bound / g_wars->drift_days);
    const s32 lately = pair.lately > 0 ? std::max(pair.lately - falls, 0) : std::min(pair.lately + falls, 0);

    // What stands outside of the bounds by the data or a script goes no farther out.
    const s32 before = pair.value + pair.untold, step = std::clamp(lately + change, -bound, bound) - lately;
    s32 value = std::clamp(before + step, std::min<s32>(bounds.least, before), std::max<s32>(bounds.most, before));
    if (const s32 border = life.r.limit.hostile_below; !bounds.may_cross)
        value = pair.value < border ? std::min(value, border - 1) : std::max(value, border);

    const s32 told = pair.drifted / measures(life).drift_told;
    pair.untold = s16(std::clamp(value - pair.value, -0x7fff, 0x7fff));
    pair.drifted = s16(std::clamp(pair.drifted + value - before, -0x7fff, 0x7fff));
    pair.lately = s16(lately + value - before);
    pair.drifted_on = today;
    if (pair.drifted / measures(life).drift_told != told && pair.untold)
    {
        life.intend(intent::Relate{from, to, pair.untold});
        pair.value = s16(pair.value + std::exchange(pair.untold, s16(0)));
    }
}

[[nodiscard]] bool drifts(const Life& life, const u8 a, const u8 b)
{
    if (a == b || a >= life.communities() || b >= life.communities())
        return false;
    const PairKind kind = life.r.pair(a, b).kind;
    return kind != PairKind::Own && kind != PairKind::Blood && living(life, a) && living(life, b);
}

// What the life has moved goes back by itself, a little on every day on which nothing is between the two.
void calm(Life& life, const u8 community)
{
    for (u32 i = 0; i < life.communities(); ++i)
    {
        const u8 other = u8(i);
        if (!drifts(life, community, other))
            continue;
        const Relation& pair = row(life.s, life.communities(), community, other);
        if (pair.drifted && tension(life, community, other) <= life.r.pair(community, other).enmity)
            shift(life, community, other,
                std::clamp<s32>(-pair.drifted, -measures(life).drift_back, measures(life).drift_back));
    }
}

// Ten days in which patrols pass each other with lowered weapons.
void make_peace(Life& life, const u8 a, const u8 b, const Index place)
{
    State& s = life.s;
    const Limit& limit = life.r.limit;
    for (const auto& [from, to] : {std::pair{a, b}, std::pair{b, a}})
    {
        Relation& pair = row(s, life.communities(), from, to);
        agitate(life, from, to, std::min(limit.truce_tension - tension(life, from, to), 0));
        pair.truce = s.now + limit.truce;
        pair.peak = 0;
    }
    journal::write(life, {.kind = EntryKind::TruceMade, .weight = g_weights->truce_made, .place = place,
        .vertex = place < life.m.places.size() ? life.m.places[place].vertex : none, .who = head(life, a),
        .whom = head(life, b), .about = b, .flags = EntryFlags::Community, .amount = s32(limit.truce / day)});
}

[[nodiscard]] bool at_war(const Campaign& war)
{
    return war.stage != WarStage::None && war.stage != WarStage::Rest;
}

// Two councils that have had enough of it come to terms once it is as quiet between them as it ever is.
void treaties(Life& life, const u8 community)
{
    const State& s = life.s;
    if (life.r.communities[community].council != Council::Faction)
        return;
    for (u32 i = 0; i < life.communities(); ++i)
    {
        const u8 other = u8(i);
        if (other == community || life.r.communities[other].council != Council::Faction || !living(life, other) ||
            !frame::hostile(life, community, other) || life.r.pair(community, other).kind == PairKind::Blood ||
            truce(life, community, other))
            continue;
        const Campaign &ours = s.campaigns[community], &theirs = s.campaigns[other];
        if ((ours.stake != none && ours.defender == other) || (theirs.stake != none && theirs.defender == community))
            continue;
        const Relation& pair = s.relations[size_t(community) * life.communities() + other];
        const s32 quiet = std::max<s32>(life.r.limit.truce_tension, life.r.pair(community, other).enmity);
        if (pair.peak >= std::max(life.r.limit.raid_tension, quiet + 1) && tension(life, community, other) <= quiet)
            make_peace(life, community, other, none);
    }
}

// ---- war ------------------------------------------------------------------------------------------------------------

using Angers = std::array<s32, Limits::communities>;

// How much is between it and each it could attack; below nothing whom it leaves alone.
[[nodiscard]] Angers angers(const Life& life, const u8 community)
{
    Angers all;
    all.fill(-1);
    for (u32 i = 0; i < life.communities(); ++i)
        if (const u8 other = u8(i); living(life, other) >= life.r.limit.least_faction &&
            frame::hostile(life, community, other) && !truce(life, community, other))
            all[i] = tension(life, community, other);
    return all;
}

// The strength of those who live at a stake or stay there now.
[[nodiscard]] s32 defence(const Life& life, const u8 attacker, const Index stake)
{
    s64 strength = 0;
    for (const Company& company : life.s.companies)
        if (company.way != Way::Gone && company.family == none8 && (company.home == stake || company.place == stake) &&
            frame::hostile(life, attacker, company.community))
            strength += companies::strength(life, company);
    return s32(std::min<s64>(strength, 0x7fffffff));
}

// Whoever of theirs stands there now.
[[nodiscard]] bool defended(const Life& life, const u8 attacker, const Index stake)
{
    bool enemies = false;
    places::each_at(life.s, life.m, stake, [&](Index, const Company& company) {
        enemies = enemies || (company.family == none8 && frame::hostile(life, attacker, company.community) &&
            fights::standing(life, company));
    });
    return enemies;
}

struct Force
{
    u32 least = 0, most = 0; // companies
    s32 aim = 0, enough = 0;
};

[[nodiscard]] Force force_of(const Life& life, const u8 community, const bool storm)
{
    const FactionMeasures& m = measures(life);
    if (storm)
        return {u32(g_wars->storm.x), u32(g_wars->storm.y), m.gathers, m.gathers_least};
    // Whoever has no faction behind him takes on the weak alone.
    const bool alone = life.r.communities[community].council == Council::Base;
    return {u32(g_wars->raid.x), u32(g_wars->raid.y), alone ? m.weaker_neighbour : m.gathers,
        alone ? m.weaker_neighbour : m.gathers_least};
}

// Who goes: their own first, the nearest, then those who fight for pay. Nobody when they would be too few.
[[nodiscard]] xr_vector<Index> troops(const Life& life, const u8 community, const Index stake, const Index base,
    const Force& force)
{
    const State& s = life.s;
    const u8 outing = life.r.outing(OutingKind::Raid), defender = s.places[stake].owner;
    xr_vector<Index> chosen;
    if (outing == none8 || defender >= life.communities())
        return chosen;

    xr_vector<std::tuple<bool, u32, u32, Index>> candidates; // hired, metres, key
    for (size_t i = 0; i < s.companies.size(); ++i)
    {
        const Company& company = s.companies[i];
        if (!idle(life, company))
            continue;
        const bool hired = company.community != community;
        if (hired && (life.r.communities[company.community].council != Council::Contract ||
            frame::hostile(life, community, company.community) || !frame::hostile(life, company.community, defender)))
            continue;
        const u32 metres = life.m.metres(company.place, base);
        if (metres <= reach_of_march(life) / g_wars->near_part && frame::may(life, Index(i), outing, stake))
            candidates.emplace_back(hired, metres, company.key, Index(i));
    }
    std::ranges::sort(candidates);

    const s64 against = defence(life, community, stake);
    s64 strength = 0;
    Roster roster(life);
    for (const auto& [hired, metres, key, index] : candidates)
    {
        if (chosen.size() >= force.most || (chosen.size() >= force.least && strength * whole >= against * force.aim))
            break;
        const Company& company = s.companies[index];
        if (!roster.spares(company))
            continue;
        roster.take(company);
        strength += companies::strength(life, company);
        chosen.push_back(index);
    }
    if (chosen.size() < force.least || strength * whole < against * force.enough)
        chosen.clear();
    return chosen;
}

// Where they gather for it: on neutral ground nobody arms against his neighbours.
[[nodiscard]] Near mustering_place(const Life& life, const u8 community, const Index stake)
{
    return nearest_own(life, community, stake, inhabited, Kinds::Neutral);
}

// How much of the land round a place is theirs, in rings, the inner the most.
[[nodiscard]] s32 influence(const Life& life, const u8 community, const Index place)
{
    s32 sum = 0;
    for (size_t i = 0; i < life.m.places.size(); ++i)
    {
        if (life.s.places[i].owner != community || Index(i) == place || !(life.m.places[i].kinds & inhabited))
            continue;
        if (const u32 metres = life.m.metres(Index(i), place); metres < g_wars->rings * measures(life).ring)
            sum += s32(g_wars->rings - metres / measures(life).ring);
    }
    return sum;
}

struct Target
{
    Index stake = none, base = none;
};

// By value, by the influence of both sides, by the way and by the danger on it as it is known where they would gather;
// what is held too well for those who can be spared is left for a better day.
[[nodiscard]] Target choose(const Life& life, const u8 community, const Angers& anger, const bool storm, Dice& dice)
{
    const State& s = life.s;
    const Limit& limit = life.r.limit;
    const u8 outing = life.r.outing(OutingKind::Raid);
    const Community& faction = life.r.communities[community];
    const u16 goal = life.r.outings[outing].goal;
    const s32 least = storm ? limit.campaign_tension : limit.raid_tension;
    const u32 within = reach_of_march(life);

    xr_vector<Target> targets;
    xr_vector<s32> weights;
    for (size_t i = 0; i < life.m.places.size(); ++i)
    {
        const Index stake = Index(i);
        const Place& ground = life.m.places[i];
        const u8 owner = s.places[i].owner;
        if (owner >= life.communities() || anger[owner] < least || !(ground.kinds & inhabited) ||
            (goal && !(ground.kinds & goal)) || (!storm && ground.kinds & Kinds::Base) ||
            !frame::may_stake(life, stake))
            continue;
        if (faction.acts[outing] == May::Asked && faction.council == Council::Faction &&
            s.places[i].first_owner != community)
            continue;
        if (std::ranges::find(s.campaigns, stake, &Campaign::stake) != s.campaigns.end())
            continue;
        const Near base = mustering_place(life, community, stake);
        if (base.place == none || base.metres > within)
            continue;

        s64 weight = ground.kinds & Kinds::Base ? g_wars->base :
            ground.kinds & Kinds::Outpost ? g_wars->outpost : g_wars->camp;
        weight += ground.kinds & (Kinds::Field | Kinds::Source) ? g_wars->with_source : 0;
        if (s.places[i].first_owner == community)
            weight += g_wars->was_theirs;
        weight = weight * std::clamp(ratio(1 + influence(life, community, stake), 1 + influence(life, owner, stake)),
            g_wars->land.x, g_wars->land.y) / whole;
        weight = weight * anger[owner] / whole;
        const u32 half = g_wars->way_halves * measures(life).ring;
        weight = weight * half / (half + base.metres);

        Index informed = none;
        places::each_at(s, life.m, base.place, [&](const Index at, const Company& company) {
            if (company.community == community && (informed == none || company.key < s.companies[informed].key))
                informed = at;
        });
        if (informed != none)
        {
            const s32 danger = roads::danger(life, s.known[informed], ground.level, stake);
            weight = weight * (whole - std::clamp(danger, 0, g_wars->danger_most)) / whole;
        }
        targets.push_back({stake, base.place});
        weights.push_back(s32(std::clamp<s64>(weight, 1, 1'000'000)));
    }
    const Force force = force_of(life, community, storm);
    for (u32 looked_at = 0; looked_at < measures(life).stakes_looked_at && !targets.empty(); ++looked_at)
    {
        const s32 best = *std::ranges::max_element(weights);
        xr_vector<s32> best_ones = weights;
        for (s32& weight : best_ones)
            if (weight < part(best, limit.near_best))
                weight = 0;
        const u32 drawn = dice.among(best_ones);
        if (drawn >= targets.size())
            break;
        if (!troops(life, community, targets[drawn].stake, targets[drawn].base, force).empty())
            return targets[drawn];
        targets.erase(targets.begin() + drawn);
        weights.erase(weights.begin() + drawn);
    }
    return {};
}

// The next evening at which raids gather.
[[nodiscard]] Time evening_after(const Life& life, const Time at)
{
    const u8 outing = life.r.outing(OutingKind::Raid);
    const u32 hours = outing == none8 ? 0 : life.r.outings[outing].hours & 0xffffff;
    u32 first = g_wars->evening;
    if (hours != 0xffffff)
        for (u32 i = g_wars->evening_from; i < 24; ++i)
            if (hours >> i & 1)
            {
                first = i;
                break;
            }
    return next_at(at, first * hour);
}

void step_at(Life& life, const u8 attacker, const Time time)
{
    life.s.campaigns[attacker].next = time;
    life.at(time, EventKind::Campaign, attacker);
}

// The council decides for war, or for a raid. Whether it was one of its orders.
bool plan_war(Life& life, const u8 community)
{
    State& s = life.s;
    const Limit& limit = life.r.limit;
    const Community& faction = life.r.communities[community];
    const Campaign& last = s.campaigns[community];
    const u8 outing = life.r.outing(OutingKind::Raid);
    if (last.stake != none || last.stage != WarStage::None || last.next > s.now || outing == none8 ||
        faction.acts[outing] == May::Never || faction.council == Council::Contract ||
        living(life, community) < limit.least_faction)
        return false;
    const Angers anger = angers(life, community);
    const s32 worst = *std::ranges::max_element(anger);
    if (worst < limit.raid_tension)
        return false;

    // The more it holds, the less it wants.
    u32 held = 0, all = 0;
    for (size_t i = 0; i < s.places.size(); ++i)
        if (s.places[i].owner < life.communities() && life.m.places[i].kinds & inhabited)
        {
            ++all;
            held += s.places[i].owner == community ? 1 : 0;
        }
    const s32 share = ratio(held, all);
    Dice dice = life.dice(u32(EventKind::Council) | 0x200, community);
    if (share >= limit.largest_share || !dice.chance(whole - ratio(share, g_wars->content * limit.largest_share)))
        return false;

    for (const bool storm : {true, false})
    {
        if (storm && (faction.council != Council::Faction || worst < limit.campaign_tension ||
            std::ranges::count_if(s.campaigns, at_war) >= s64(limit.campaigns)))
            continue;
        const Target target = choose(life, community, anger, storm, dice);
        if (target.stake == none)
            continue;
        const u8 defender = s.places[target.stake].owner;
        s.campaigns[community] = {.attacker = community, .defender = defender,
            .stage = storm ? WarStage::Muster : WarStage::None, .stake = target.stake, .base = target.base,
            .began = s.now};
        step_at(life, community, evening_after(life, s.now + g_wars->after_choice));
        if (storm)
            journal::write(life, {.kind = EntryKind::CampaignBegan, .weight = g_weights->campaign_began,
                .place = target.base, .vertex = life.m.places[target.base].vertex, .who = head(life, community),
                .whom = head(life, defender), .about = defender, .flags = EntryFlags::Community});
        return true;
    }
    return false;
}

// Those who are at it: sent to this stake and not yet recalled, fled or gone home.
[[nodiscard]] xr_vector<Index> raiders(const Life& life, const Campaign& war)
{
    const u8 outing = life.r.outing(OutingKind::Raid);
    xr_vector<Index> all;
    for (size_t i = 0; i < life.s.companies.size() && outing != none8; ++i)
    {
        const Company& company = life.s.companies[i];
        const Index at = company.way == Way::Walks ? company.goal : company.place;
        if (company.way != Way::Gone && company.family == none8 && company.outing == outing &&
            company.purpose == war.stake && (at == war.stake || at == war.base) &&
            !(company.flags & (Flags::Held | Flags::Home)))
            all.push_back(Index(i));
    }
    return all;
}

void recall(Life& life, const xr_vector<Index>& all)
{
    for (const Index i : all)
        if (const Way way = life.s.companies[i].way; way == Way::Stays || way == Way::Walks)
            companies::go_home(life, i);
}

void finish(Life& life, const u8 attacker, const bool won)
{
    State& s = life.s;
    const Campaign war = s.campaigns[attacker];
    s.campaigns[attacker] = {.attacker = attacker};
    // (Whoever has taken the place holds it for some hours.)
    xr_vector<Index> back = raiders(life, war);
    std::erase_if(back, [&](const Index i) { return won && s.companies[i].place == war.stake; });
    recall(life, back);
    if (war.stage == WarStage::None)
    {
        s.campaigns[attacker].next = s.now + measures(life).raid_rest;
        return;
    }
    s.campaigns[attacker].stage = WarStage::Rest;
    step_at(life, attacker, s.now + life.r.limit.truce);
    journal::write(life, {.kind = EntryKind::CampaignOver, .weight = g_weights->campaign_over,
        .place = war.stake, .vertex = life.m.places[war.stake].vertex, .who = head(life, attacker),
        .whom = head(life, war.defender), .about = war.defender, .flags = EntryFlags::Community,
        .amount = won ? 1 : 0});
    if (life.r.pair(attacker, war.defender).kind != PairKind::Blood && living(life, war.defender))
        make_peace(life, attacker, war.defender, war.stake);
}

// The stake is theirs: some of them live there from now on, whoever lived there looks for another home.
void take_stake(Life& life, const u8 attacker, const xr_vector<Index>& there)
{
    State& s = life.s;
    const Index stake = s.campaigns[attacker].stake;
    xr_vector<Index> own;
    for (const Index i : there)
        if (s.companies[i].community == attacker)
            own.push_back(i);
    std::ranges::sort(own, [&](const Index a, const Index b) {
        const Company &one = s.companies[a], &other = s.companies[b];
        return std::pair(other.count, one.key) < std::pair(one.count, other.key);
    });
    // (Who fights for pay does not stay: others come to live there, or nobody does.)
    const Index comes = own.empty() ? settler(life, attacker, stake) : none;
    places::own(life, stake, own.empty() && comes == none ? none8 : attacker, false);
    if (comes != none)
    {
        rehome(life, comes, stake);
        companies::go_home(life, comes);
    }
    const u32 least = places::to_hold(life, stake);
    u32 stay = 0;
    for (const Index i : own)
    {
        if (stay >= least)
            break;
        stay += s.companies[i].count;
        rehome(life, i, stake);
        companies::stay(life, i, stake, s.now + g_wars->kept_for);
    }

    xr_vector<Index> homeless;
    for (size_t i = 0; i < s.companies.size(); ++i)
        if (const Company& company = s.companies[i]; company.way != Way::Gone && company.family == none8 &&
            company.home == stake && frame::hostile(life, attacker, company.community))
            homeless.push_back(Index(i));
    for (const Index i : homeless)
        companies::lost_home(life, i);
    finish(life, attacker, true);
}

void beaten_off(Life& life, const u8 attacker)
{
    State& s = life.s;
    Campaign& war = s.campaigns[attacker];
    ++war.tries;
    const s32 alive = s32(count_living(life, attacker));
    const s32 lost = std::clamp(ratio(std::max(s32(war.alive) - alive, 0), std::max<s32>(war.sent, 1)), 0, whole);
    war.morale -= g_wars->beaten + lost / g_wars->losses_part;
    if (war.stage == WarStage::None || war.tries >= measures(life).most_tries || war.morale < g_wars->spirit_least ||
        since(s.now, war.began) >= measures(life).longest_campaign)
    {
        finish(life, attacker, false);
        return;
    }
    recall(life, raiders(life, war));
    war.stage = WarStage::Muster;
    step_at(life, attacker, evening_after(life, s.now + g_wars->after_defeat));
}

// Nobody could be gathered, or nobody came: another evening, as long as the campaign has time.
void put_off(Life& life, const u8 attacker)
{
    Campaign& war = life.s.campaigns[attacker];
    if (war.stage == WarStage::None || since(life.s.now, war.began) >= measures(life).longest_campaign)
    {
        finish(life, attacker, false);
        return;
    }
    war.stage = WarStage::Muster;
    step_at(life, attacker, evening_after(life, life.s.now + g_wars->after_defeat));
}

[[nodiscard]] Time way_to(const Life& life, const Index company, const Index from, const Index to)
{
    const u32 metres = life.m.metres(from, to);
    return metres == ~0u ? 0 : roads::travel(life, life.s.companies[company], metres);
}

// In the evening: to the base, where everybody sees them.
void muster(Life& life, const u8 attacker)
{
    State& s = life.s;
    const Campaign war = s.campaigns[attacker];
    const u8 outing = life.r.outing(OutingKind::Raid);
    const xr_vector<Index> chosen = troops(life, attacker, war.stake, war.base, force_of(life, attacker, true));
    Time longest = 0;
    for (const Index i : chosen)
        longest = std::max(longest, way_to(life, i, war.base, war.stake));
    const Time march = std::max(s.now + g_wars->musters, since(next_at(s.now, measures(life).dawn), longest));
    u32 gathered = 0;
    for (const Index i : chosen)
        gathered += send(life, i, war.base, outing, Urgency::Order, march + g_wars->waits - s.now, war.stake) ? 1 : 0;
    if (!gathered)
    {
        put_off(life, attacker);
        return;
    }
    s.campaigns[attacker].stage = WarStage::March;
    step_at(life, attacker, march);
}

// They set out for the stake; the look at it comes when the slowest should be there.
void set_forth(Life& life, const u8 attacker, const xr_vector<Index>& companies_sent)
{
    State& s = life.s;
    const Campaign war = s.campaigns[attacker];
    const u8 outing = life.r.outing(OutingKind::Raid);
    Time longest = 0;
    u32 sent = 0;
    for (const Index i : companies_sent)
    {
        const Company& company = s.companies[i];
        const u32 heads = company.count;
        const Time way = way_to(life, i, company.place, war.stake);
        if (!send(life, i, war.stake, outing, Urgency::Order, measures(life).assault_stays, war.stake))
            continue;
        longest = std::max(longest, way);
        sent += heads;
    }
    if (!sent)
    {
        put_off(life, attacker);
        return;
    }
    Campaign& under_way = s.campaigns[attacker];
    under_way.sent = u16(std::min(sent, 0xffffu));
    under_way.alive = u16(std::min(count_living(life, attacker), 0xffffu));
    if (war.stage != WarStage::None)
        under_way.stage = WarStage::Assault;
    step_at(life, attacker, s.now + longest + measures(life).look);
}

void march_out(Life& life, const u8 attacker)
{
    const Campaign& war = life.s.campaigns[attacker];
    xr_vector<Index> gathered;
    for (const Index i : raiders(life, war))
        if (life.s.companies[i].way == Way::Stays && life.s.companies[i].place == war.base)
            gathered.push_back(i);
    set_forth(life, attacker, gathered);
}

// A raid sets out from where its people live.
void raid(Life& life, const u8 attacker)
{
    const Force force = force_of(life, attacker, false);
    const auto gathered = [&] {
        const Campaign& war = life.s.campaigns[attacker];
        return troops(life, attacker, war.stake, war.base, force);
    };
    xr_vector<Index> chosen = gathered();
    // By the evening those whom the council had in mind may be elsewhere: whoever is there takes what is within reach.
    if (chosen.empty())
    {
        Dice dice = life.dice(u32(EventKind::Campaign) | 0x200, attacker);
        const Target other = choose(life, attacker, angers(life, attacker), false, dice);
        if (other.stake != none)
        {
            Campaign& war = life.s.campaigns[attacker];
            war.stake = other.stake, war.base = other.base;
            war.defender = life.s.places[other.stake].owner;
            chosen = gathered();
        }
    }
    if (chosen.empty())
    {
        finish(life, attacker, false);
        return;
    }
    const Campaign war = life.s.campaigns[attacker];
    const Index leads = companies::leader(life.s, life.s.companies[chosen[0]]);
    life.s.campaigns[attacker].tries = 1; // it is under way
    journal::write(life, {.kind = EntryKind::Ordered, .weight = g_weights->raid_ordered, .place = war.base,
        .vertex = life.m.places[war.base].vertex, .who = leads == none ? nobody : life.s.people[leads].serial,
        .about = war.defender, .flags = EntryFlags::Community});
    set_forth(life, attacker, chosen);
}

void assault(Life& life, const u8 attacker)
{
    State& s = life.s;
    const Campaign war = s.campaigns[attacker];
    xr_vector<Index> there, late;
    bool under_way = false;
    for (const Index i : raiders(life, war))
    {
        const Company& company = s.companies[i];
        if (company.way != Way::Stays)
            under_way = true;
        else if (company.place == war.stake)
            there.push_back(i);
        else
            late.push_back(i);
    }
    const bool enemies = defended(life, attacker, war.stake);
    if (!there.empty() && !enemies)
    {
        take_stake(life, attacker, there);
        return;
    }
    if (there.empty() && !under_way)
    {
        beaten_off(life, attacker);
        return;
    }
    // Whoever came to the base after the others had left follows them.
    const u8 outing = life.r.outing(OutingKind::Raid);
    for (const Index i : late)
        send(life, i, war.stake, outing, Urgency::Order, measures(life).assault_stays, war.stake);
    // Two that stand at one place and have not begun yet meet again.
    if (!there.empty() && s.companies[there[0]].way == Way::Stays)
        meetings::at_place(life, there[0], war.stake);
    step_at(life, attacker, s.now + measures(life).look);
}

// ---- posts ----------------------------------------------------------------------------------------------------------

// Outposts of theirs where nobody stands guard.
void relieve(Life& life, const u8 community, u32& orders)
{
    const State& s = life.s;
    const u8 outing = life.r.outing(OutingKind::Relief);
    if (outing == none8 || life.r.communities[community].acts[outing] == May::Never)
        return;
    for (size_t i = 0; i < life.m.places.size() && orders; ++i)
    {
        const Index place = Index(i);
        if (s.places[i].owner != community || !outpost(life.m.places[i]) ||
            places::garrison(life, place) >= places::least_garrison(life, place))
            continue;
        const bool awaited = std::ranges::any_of(s.companies, [&](const Company& company) {
            return company.way == Way::Walks && company.goal == place && company.community == community;
        });
        const Index company = awaited ? none :
            nearest_free(life, community, outing, place, reach_of_march(life) / g_wars->near_part);
        if (company != none && send(life, company, place, outing, Urgency::Rota, measures(life).watch, place))
            --orders;
    }
}

// What costs the most to hold: the outpost farthest from their bases with the fewest people.
[[nodiscard]] Index outlying(const Life& life, const u8 community)
{
    const State& s = life.s;
    constexpr u16 stays_there = Flags::Held | Flags::Asked | Flags::Foreign | Flags::Protected | Flags::Player |
        Flags::Resident;
    xr_vector<u16> people_of(life.m.places.size());
    xr_vector<bool> bound(life.m.places.size());
    for (const Company& company : s.companies)
    {
        if (company.way == Way::Gone || company.family != none8 || company.home >= people_of.size())
            continue;
        people_of[company.home] = u16(people_of[company.home] + company.count);
        if (company.flags & stays_there)
            bound[company.home] = true;
    }
    Index worst = none;
    s64 most = 0;
    for (size_t i = 0; i < life.m.places.size(); ++i)
    {
        const PlaceState& state = s.places[i];
        if (state.owner != community || state.first_owner != community || !outpost(life.m.places[i]) || bound[i] ||
            life.m.places[i].told || Index(i) == s.player.place ||
            state.flags & (PlaceFlags::Told | PlaceFlags::Homes | PlaceFlags::Claimed | PlaceFlags::Given) ||
            (state.changed && since(s.now, state.changed) < measures(life).changed_lately))
            continue;
        const Near base = nearest_own(life, community, Index(i), Kinds::Base);
        const Posts& m = *g_posts;
        const s64 weight = 1 + s64(std::min(base.metres, m.way_counted)) + m.way_counted -
            m.for_each * std::min<s64>(people_of[i], m.people_counted);
        if (weight <= most)
            continue;
        most = weight;
        worst = Index(i);
    }
    return worst;
}

bool give_up(Life& life, const u8 community)
{
    State& s = life.s;
    const Index place = outlying(life, community);
    if (place == none || std::ranges::count(s.places, community, &PlaceState::owner) < 2)
        return false;
    xr_vector<Index> leave;
    for (size_t i = 0; i < s.companies.size(); ++i)
        if (s.companies[i].way != Way::Gone && s.companies[i].community == community && s.companies[i].home == place)
            leave.push_back(Index(i));
    const xr_vector<u16> live = homes(life, none8);
    Index next_home = none;
    u32 least = ~0u;
    for (size_t i = 0; i < life.m.places.size(); ++i)
    {
        if (s.places[i].owner != community || Index(i) == place || !(life.m.places[i].kinds & inhabited) ||
            live[i] + leave.size() > std::max<u32>(life.m.places[i].room, 1))
            continue;
        if (const u32 metres = life.m.metres(place, Index(i)); metres < least)
        {
            least = metres;
            next_home = Index(i);
        }
    }
    if (next_home != none)
        for (const Index i : leave)
            rehome(life, i, next_home);
    places::own(life, place, none8, false);
    for (const Index i : leave)
    {
        const Company& company = s.companies[i];
        if (company.way != Way::Stays && company.way != Way::Walks)
            continue;
        if (company.home == place)
            companies::lost_home(life, i);
        else if (company.place == place || company.goal == place)
            companies::go_home(life, i);
    }
    return true;
}

// An empty camp or post near what is theirs, or one that was theirs at the beginning.
bool settle(Life& life, const u8 community)
{
    State& s = life.s;
    const xr_vector<u16> live = homes(life, none8);
    xr_vector<Index> empty;
    xr_vector<s32> weights;
    for (size_t i = 0; i < life.m.places.size(); ++i)
    {
        const Place& ground = life.m.places[i];
        const PlaceState& state = s.places[i];
        if (state.owner != none8 || !(ground.kinds & (Kinds::Outpost | Kinds::Camp)) || ground.kinds & Kinds::Neutral ||
            ground.told || ground.vertex == none || live[i] || state.stay || state.beasts || !ground.room ||
            state.flags & (PlaceFlags::Told | PlaceFlags::Closed | PlaceFlags::Homes | PlaceFlags::Claimed) ||
            (state.changed && since(s.now, state.changed) < g_posts->left_alone) || Index(i) == s.player.place ||
            read::fear(s, life.r, Index(i), s.now) >= g_posts->fear_most)
            continue;
        const bool was_theirs = state.first_owner == community;
        if (!was_theirs && !frame::at_home(life, community, ground.level))
            continue;
        const Near own = nearest_own(life, community, Index(i));
        if (own.place == none || own.metres > (was_theirs ? reach_of_march(life) : g_wars->rings * measures(life).ring))
            continue;
        empty.push_back(Index(i));
        weights.push_back((was_theirs ? g_posts->theirs_weight : outpost(ground) ? g_posts->outpost_weight : 1) *
            s32(1'000'000 / (measures(life).ring + own.metres)));
    }
    Dice dice = life.dice(u32(EventKind::Council) | 0x400, community);
    const u32 drawn = dice.among(weights);
    if (drawn >= empty.size())
        return false;
    const Index company = settler(life, community, empty[drawn]);
    if (company == none)
        return false;
    rehome(life, company, empty[drawn]);
    companies::go_home(life, company);
    return true;
}

// The share of its first camps and outposts a faction can hold falls with the age of the Zone (LIFE.md, 12): what is
// lost beyond it is not settled again. What it won or settled since then is not counted among those it gives up.
void hold_posts(Life& life, const u8 community, u32& orders)
{
    if (!orders)
        return;
    u32 posts = 0, camps = 0, kept = 0, held = 0;
    for (size_t i = 0; i < life.m.places.size(); ++i)
    {
        if (!(life.m.places[i].kinds & inhabited) || life.m.places[i].kinds & Kinds::Base)
            continue;
        const PlaceState& state = life.s.places[i];
        const bool first = state.first_owner == community, now = state.owner == community;
        held += now ? 1 : 0;
        if (!outpost(life.m.places[i]))
            camps += first ? 1 : 0;
        else
        {
            posts += first ? 1 : 0;
            kept += first && now ? 1 : 0;
        }
    }
    const s32 share = std::clamp(life.r.communities[community].outposts(zone::age(life)), 0, whole);
    const auto keeps = [&](const u32 of) { return u32((s64(of) * share + whole - 1) / whole); };
    // Most are lost in a fight; what is given up is only what nobody came for.
    const u32 for_nothing = (posts + g_posts->kept_part - 1) / g_posts->kept_part;
    if (kept > keeps(posts) + for_nothing ? give_up(life, community) :
                                            held < keeps(camps + posts) && settle(life, community))
        --orders;
}

// ---- who comes ------------------------------------------------------------------------------------------------------

// Who earns nothing of his own is paid by his faction, each on a day of his own.
void pay_wages(Life& life, const u8 community)
{
    if (!life.r.communities[community].wages)
        return;
    const u8 outing = life.r.outing(OutingKind::Patrol);
    const s32 pay = outing == none8 ? 0 : life.r.outings[outing].pay;
    for (size_t i = 0; i < life.s.people.size(); ++i)
    {
        Person& person = life.s.people[i];
        if (!person.alive() || person.community != community || person.freedom >= Freedom::Tethered ||
            people::need(life, person, Need::Pay, life.s.now) < whole)
            continue;
        people::satisfy(life, person, Need::Pay, whole);
        if (pay > 0)
            people::earn(life, Index(i), pay * (1 + person.step));
    }
}

// By its dream somebody may go over to others, which counts at once.
void ask_dreams(Life& life, const u8 community)
{
    const State& s = life.s;
    for (size_t i = 0; i < s.people.size(); ++i)
    {
        const Person& person = s.people[i];
        if (!person.alive() || person.community != community || person.company >= s.companies.size())
            continue;
        if (const Company& company = s.companies[person.company]; company.way == Way::Stays && company.place != none)
            people::dream(life, Index(i));
    }
}

// By which way they enter: the nearest source of their own, else any. Who has no word rises where he stays.
[[nodiscard]] Index comes_by(const Life& life, const u8 community, const Index place)
{
    if (!life.r.communities[community].speaks)
        return place;
    Near own, any;
    for (size_t i = 0; i < life.m.places.size(); ++i)
    {
        if (!(life.m.places[i].kinds & Kinds::Source) || Index(i) == life.s.player.place)
            continue;
        const u32 metres = life.m.metres(Index(i), place);
        if (metres < any.metres)
            any = {Index(i), metres};
        if (life.m.places[i].sources & community_bit(community) && metres < own.metres)
            own = {Index(i), metres};
    }
    return own.place != none ? own.place : any.place;
}

// Where somebody is missed: a line admits more than live there, or the place is their own; and there is room, which is
// for those who are there: some of them are always out. Whom no line brings anywhere nobody can bring.
[[nodiscard]] Index misses(const Life& life, const u8 community, Dice& dice)
{
    const State& s = life.s;
    const xr_vector<u16> kin = homes(life, community), all = homes(life, none8);
    xr_vector<s32> weights(life.m.places.size());
    bool brought = false;
    for (size_t i = 0; i < weights.size(); ++i)
    {
        const Place& ground = life.m.places[i];
        const PlaceState& state = s.places[i];
        const bool own = state.owner == community;
        const s32 line = s.line(life.r, Index(i), community), left = std::max(line - kin[i], own ? 1 : 0);
        brought = brought || line;
        if (left <= 0 || ground.vertex == none || state.flags & PlaceFlags::Closed || Index(i) == s.player.place ||
            all[i] > std::max<u32>(ground.room, 1) || frame::hostile(life, community, state.owner))
            continue;
        weights[i] = left * (own && !kin[i] ? g_posts->to_own_empty : own ? g_posts->to_own : 1);
    }
    if (!brought)
        return none;
    const u32 drawn = dice.among(weights);
    return drawn < weights.size() ? Index(drawn) : none;
}

// Somebody who knows the way goes to meet them.
void send_guide(Life& life, const u8 community, const Index source, const Index place)
{
    const u8 outing = life.r.outing(OutingKind::Guide);
    if (outing == none8 || source == place || !(life.r.outings[outing].hours >> hour_of(life.s.now) & 1))
        return;
    if (const Index guide = nearest_free(life, community, outing, source, measures(life).meets_them);
        guide != none && frame::may_lead(life, guide, outing, place))
        send(life, guide, source, outing, Urgency::Role, g_posts->guide_waits, place);
}
} // namespace

// ---- the beginning --------------------------------------------------------------------------------------------------

void compose(Life& life)
{
    State& s = life.s;
    const s32 age = zone::age(life);
    for (u32 i = 0; i < life.communities(); ++i)
    {
        // Whoever is alive now is what the curve and the option leave of the start (LIFE.md, 15).
        const u32 alive = count_living(life, u8(i));
        const s64 option = s.people_option > 0 ? s.people_option : whole;
        const s64 left = life.r.communities[i].population(age) * option / whole;
        const s64 start = left > 0 ? (s64(alive) * whole + left / 2) / left : alive;
        s.populations[i] = {.start = u16(std::min<s64>(start, 0xffff)), .alive = u16(std::min(alive, 0xffffu)),
            .last_party = s.now};
        s.campaigns[i] = {.attacker = u8(i)};
    }
    for (Relation& pair : s.relations)
        pair = {.value = pair.value, .at = s.now, .drifted_on = u16(day_of(s.now))};
}

// ---- days of their own ----------------------------------------------------------------------------------------------

void council(Life& life, const u8 community)
{
    life.at(life.s.now + day, EventKind::Council, community);
    if (community >= life.communities() || life.r.communities[community].council == Council::None ||
        !living(life, community))
        return;
    treaties(life, community);
    u32 orders = measures(life).orders_a_day;
    if (plan_war(life, community))
        --orders;
    relieve(life, community, orders);
    hold_posts(life, community, orders);
}

void campaign(Life& life, const u8 attacker)
{
    State& s = life.s;
    if (attacker >= s.campaigns.size() || attacker >= life.communities())
        return;
    const Campaign war = s.campaigns[attacker];
    if (s.now < war.next)
        return; // a step of an older one
    if (war.stake == none)
    {
        if (war.stage == WarStage::Rest)
            s.campaigns[attacker].stage = WarStage::None;
        return;
    }
    if (war.stake >= s.places.size() || war.defender >= life.communities())
    {
        s.campaigns[attacker] = {.attacker = attacker};
        return;
    }
    // The world has gone on without it: the place has other masters, or there is peace.
    if (s.places[war.stake].owner != war.defender || !frame::hostile(life, attacker, war.defender) ||
        truce(life, attacker, war.defender))
    {
        finish(life, attacker, s.places[war.stake].owner == attacker);
        return;
    }
    // Before they gather: they need a place to gather at.
    const bool before = war.stage == WarStage::Muster || (war.stage == WarStage::None && !war.tries);
    if (before && (war.base >= s.places.size() || s.places[war.base].owner != attacker))
    {
        const Near base = mustering_place(life, attacker, war.stake);
        if (base.place == none || base.metres > reach_of_march(life))
        {
            finish(life, attacker, false);
            return;
        }
        s.campaigns[attacker].base = base.place;
    }
    switch (war.stage)
    {
    case WarStage::None: war.tries ? assault(life, attacker) : raid(life, attacker); break;
    case WarStage::Muster: muster(life, attacker); break;
    case WarStage::March: march_out(life, attacker); break;
    case WarStage::Assault: assault(life, attacker); break;
    case WarStage::Rest: break;
    }
}

void arrivals(Life& life, const u8 community)
{
    State& s = life.s;
    life.at(s.now + day, EventKind::Arrivals, community);
    if (community >= life.communities())
        return;
    const Community& faction = life.r.communities[community];
    const Limit& limit = life.r.limit;
    Population& population = s.populations[community];
    population.alive = u16(std::min(count_living(life, community), 0xffffu));
    calm(life, community);
    pay_wages(life, community);
    ask_dreams(life, community);
    // Who has no council gives up and settles posts all the same, one a day.
    if (u32 orders = 1; faction.council == Council::None && population.alive)
        hold_posts(life, community, orders);

    const s64 of_start = s64(population.start) * faction.population(zone::age(life)) / whole;
    s64 wanted = of_start * s.people_option / whole;
    if (s.people_option > 0)
        wanted = std::max<s64>(wanted, std::min<u32>(population.start, limit.least_faction));
    const s64 each = std::max((s64(faction.least) + faction.most + 1) / 2, s64(1)); // people of a squad
    const s64 there = population.alive +
        each * std::ranges::count_if(s.births, [&](const Birth& birth) { return birth.community == community; });
    s64 missing = wanted - there;
    if (missing <= 0 || missing * whole <= wanted * limit.dead_band)
    {
        population.due = 0;
        return;
    }
    s32 parties = there * whole < wanted * limit.two_parties_below ? g_posts->parties_few : 1;
    if (there < limit.least_faction)
        parties *= g_posts->times_fewest;
    population.due = std::clamp(std::max(population.due, 0) + parties * faction.newcomers, 0, g_posts->due_most);

    Dice dice = life.dice(u32(EventKind::Arrivals) | 0x200, community);
    while (population.due >= whole && missing > 0)
    {
        const s64 size = dice.between(s32(limit.party_least), s32(limit.party_most));
        Index from = none, place = none;
        for (s64 heads = 0; heads < size && missing > 0; heads += each)
        {
            const Index home = misses(life, community, dice);
            const Index source = home == none ? none : comes_by(life, community, home);
            if (source == none)
                break;
            const u32 number = life.intend(
                intent::Bear{.place = home, .from = source, .community = community, .since = s.now}).number;
            s.births.push_back(
                {.intent = number, .place = home, .from = source, .community = community, .since = s.now});
            missing -= each;
            from = source;
            place = home;
        }
        if (from == none)
            break; // no line is open: tomorrow
        population.due -= whole;
        population.last_party = s.now;
        send_guide(life, community, from, place);
    }
}

void bring(Life& life, const fact::Bring& told)
{
    State& s = life.s;
    const bool of_people = told.community < life.communities(), of_beasts = told.family < life.families();
    const Index place = told.home < life.m.places.size() ? told.home : told.source;
    if (of_people == of_beasts || place >= life.m.places.size())
        return;
    Index from = told.source < life.m.places.size() ? told.source : place;
    if (told.source >= life.m.places.size() && of_people)
        if (const Index source = comes_by(life, told.community, place); source != none)
            from = source;
    const u32 number = life.intend(intent::Bear{.place = place, .from = from, .community = told.community,
        .family = told.family, .section = told.section, .since = s.now}).number;
    s.births.push_back({.intent = number, .place = place, .from = from, .community = told.community,
        .family = told.family, .since = s.now});
    // One who does not come goes back to the account; so he is taken from it now, whoever wished for him.
    if (of_people)
        s.populations[told.community].due -= whole;
    else if (const Index region = life.m.places[place].region; region < s.regions.size())
        s.accounts[size_t(region) * life.families() + told.family].due -= whole;
}

// ---- what happens between them --------------------------------------------------------------------------------------

void tension(Life& life, const u8 a, const u8 b, const s32 change)
{
    if (a == b || a >= life.communities() || b >= life.communities() || !change ||
        life.r.pair(a, b).kind == PairKind::Own)
        return;
    // A man of a small faction is missed more than one of a large one.
    const s32 larger = s32(std::max({living(life, a), living(life, b), measures(life).measured_by}));
    const s32 step = change > 0 ? std::max(change * s32(measures(life).measured_by) / larger, 1) : change;
    agitate(life, a, b, step);
    agitate(life, b, a, step);
    if (step > 0)
        drift(life, a, b, -step / g_wars->drift_part);
}

s32 tension(const Life& life, const u8 a, const u8 b)
{
    return read::tension(life.s, life.r, a, b, life.s.now);
}

void drift(Life& life, const u8 a, const u8 b, const s32 change)
{
    if (!change || !drifts(life, a, b))
        return;
    shift(life, a, b, change);
    shift(life, b, a, change);
}

s32 relation(const Life& life, const u8 a, const u8 b)
{
    if (a >= life.communities() || b >= life.communities())
        return 0;
    return life.s.relations[size_t(a) * life.communities() + b].value;
}

bool truce(const Life& life, const u8 a, const u8 b)
{
    return a != b && a < life.communities() && b < life.communities() &&
        life.s.relations[size_t(a) * life.communities() + b].truce > life.s.now;
}

void place_changed(Life& life, const Index place, const u8 was, const u8 is)
{
    if (place >= life.m.places.size() || was == is)
        return;
    const Place& ground = life.m.places[place];
    if (ground.kinds & Kinds::Base && (was == none8) != (is == none8))
        zone::mark(life, ground.region, is == none8 ? life.r.zone.base : -life.r.zone.base);
    if (was != none8 && is != none8 && frame::hostile(life, was, is))
        tension(life, was, is, life.r.limit.tension_place);
}
} // namespace life::factions
