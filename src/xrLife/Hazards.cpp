// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "Systems.h"

// One event, the whole Zone, at one hour (LIFE.md, 12). The scripts keep the hour and the sky on the player's level;
// every other level has it earlier or later by its distance from the centre. The phases follow from the state alone, so
// an event of an hour that was changed since finds nothing to do.
namespace life::hazards
{
namespace
{
// configs\engine\life_world.ltx
struct Emissions
{
    s64 unplaced, shifted_by;
    s32 frailty;

    void Read(const Tuning::Section& in)
    {
        in(unplaced, "unplaced", 0, 1000);
        in(frailty, "frailty", 0);
        in(shifted_by, "shifted_by", 0);
    }
};
const Tuning::Table<Emissions> g_emissions{"engine_life_emissions"};

[[nodiscard]] const HazardMeasures& measures(const Life& life) { return life.r.measures.hazards; }

bool harmful(const Hazard& row) { return row.harm > 0 || row.hurts > 0; }

// ---- the hours of a level -------------------------------------------------------------------------------------------

s64 lag(const Life& life, const Hazard& row, const HazardState& state, const Index level)
{
    const auto from_centre = [&](const Index of) {
        return of < life.m.levels.size() ? s64(life.m.levels[of].from_centre) : g_emissions->unplaced;
    };
    return s64(row.spread) * (from_centre(level) - from_centre(state.level)) / whole;
}

Time moment(const s64 at) { return Time(std::clamp<s64>(at, 1, s64(never) - 1)); }

Time first_begins(const Life& life, const Hazard& row, const HazardState& state)
{
    s64 least = 0;
    for (size_t i = 0; i < life.m.levels.size(); ++i)
        least = std::min(least, lag(life, row, state, Index(i)));
    return moment(s64(state.hour) + least);
}

Time announced(const Life& life, const Hazard& row, const HazardState& state)
{
    return moment(s64(first_begins(life, row, state)) - row.warning);
}

// Nowhere before it began at all: the scripts may begin it without a word.
Time level_begins(const Life& life, const Hazard& row, const HazardState& state, const Index level)
{
    return std::max(moment(s64(state.hour) + lag(life, row, state, level)), state.last);
}

Time level_ends(const Life& life, const Hazard& row, const HazardState& state, const Index level)
{
    return level == state.level && state.until ? state.until : level_begins(life, row, state, level) + row.length;
}

Time last_ends(const Life& life, const Hazard& row, const HazardState& state)
{
    Time last = state.last + row.length;
    for (size_t i = 0; i < life.m.levels.size(); ++i)
        last = std::max(last, level_ends(life, row, state, Index(i)));
    return last;
}

bool goes_on(const Life& life, const u32 hazard, const Index level)
{
    const HazardState& state = life.s.hazards[hazard];
    return (state.phase == HazardPhase::Warned || state.phase == HazardPhase::Rages) &&
        life.s.now < level_ends(life, life.r.hazards[hazard], state, level);
}

// ---- where somebody is ----------------------------------------------------------------------------------------------

bool under_ground(const Life& life, const Index level)
{
    const Level& where = life.m.levels[level];
    for (u32 i = 0; i < where.places; ++i)
        if (!(life.m.places[where.first_place + i].kinds & Kinds::Underground))
            return false;
    return where.places != 0;
}

// Whoever goes with another company is where that one is.
const Company& ahead_of(const State& s, const Company& company)
{
    return company.flags & Flags::Led && company.with < s.companies.size() ? s.companies[company.with] : company;
}

Index level_of(const Life& life, const Company& company)
{
    const Company& there = ahead_of(life.s, company);
    if (there.place < life.m.places.size())
        return life.m.places[there.place].level;
    return there.vertex < life.m.vertices.size() ? life.m.vertices[there.vertex].level : none;
}

bool shelters(const Life& life, const Company& company)
{
    return company.way != Way::Walks && company.place < life.m.places.size() &&
        life.m.places[company.place].kinds & (Kinds::Shelter | Kinds::Underground);
}

// Whom the core leads and a hazard concerns. Whom a script leads is left to it, the harm included: he could not hide.
bool ours(const Life& life, const Company& company)
{
    return company.way != Way::Gone && company.family == none8 && company.count &&
        !(company.flags & (Flags::Held | Flags::Foreign | Flags::Player)) &&
        company.community < life.communities() && !life.r.communities[company.community].spared;
}

// ---- the warning ----------------------------------------------------------------------------------------------------

// The nearest shelter with room that is reached in time; late is better than not at all.
Index refuge(const Life& life, const Hazard& row, const HazardState& state, const Index company)
{
    const Index level = level_of(life, life.s.companies[company]);
    const Time left = since(level_begins(life, row, state, level), life.s.now);
    const Index near_one = choice::shelter(life, company, left);
    return near_one != none ? near_one : choice::shelter(life, company, left + row.length);
}

bool full(const Life& life, const Index place)
{
    return u32(life.s.places[place].stay) + life.s.places[place].coming >= life.m.places[place].room;
}

void hide(Life& life, const u8 hazard, const Index company, const Index place)
{
    State& s = life.s;
    if (place == none)
        return;
    {
        const Company& c = s.companies[company];
        if (c.way == Way::Walks && c.goal != place)
            companies::turn_back(life, company, place);
        else if (c.way == Way::Stays && c.place != place)
        {
            const Time stays = since(over(life, life.m.places[place].level), s.now) + measures(life).parting;
            companies::set_out(life, company, place, none8, Urgency::Danger, stays);
        }
    }
    Company& c = s.companies[company];
    if (c.way != Way::Stays && c.way != Way::Walks)
        return;
    c.flags = u16(c.flags | Flags::Hides);
    c.hazard = hazard;
}

void wake(Life& life, const Index level, const bool emission)
{
    const size_t first = level == none ? 0 : life.m.levels[level].first_place;
    const size_t end = level == none ? life.m.places.size() : first + life.m.levels[level].places;
    for (size_t i = first; i < end; ++i)
        if (life.s.places[i].stay)
            days::wake(life, Index(i), emission);
}

// Everybody looks at the sky at once: whoever has a word for his enemy lets him go, and all who can go into shelter.
void warn(Life& life, const u8 hazard)
{
    State& s = life.s;
    const Hazard& row = life.r.hazards[hazard];
    HazardState& state = s.hazards[hazard];
    state.phase = HazardPhase::Warned;
    state.level = s.player.level;
    state.until = 0;
    state.followed = false;
    state.levels_done = 0;
    state.turned = 0;
    state.dead = 0;
    life.at(first_begins(life, row, state), EventKind::Hazard, hazard);
    if (!harmful(row))
        return;

    xr_vector<u32> broken_off;
    for (const Fight& fight : s.fights)
    {
        const Index a = fight.sides[0][0], b = fight.sides[1][0];
        if (a < s.companies.size() && b < s.companies.size() &&
            frame::pair(life, s.companies[a], s.companies[b]) != PairKind::Blood)
            broken_off.push_back(fight.key);
    }
    for (const u32 key : broken_off)
        fights::end(life, key, 2);

    xr_vector<Index> seekers;
    for (size_t i = 0; i < s.companies.size(); ++i)
    {
        Company& c = s.companies[i];
        // (Those who hold a captive answer for him.)
        if (!ours(life, c) || c.way == Way::Fights || c.flags & (Flags::Led | Flags::Captive))
            continue;
        const Index level = level_of(life, c);
        if (level == none || under_ground(life, level))
            continue;
        if (shelters(life, c))
            c.flags = u16(c.flags | Flags::Hides), c.hazard = hazard;
        else if (!(c.flags & Flags::Resident))
            seekers.push_back(Index(i));
    }
    xr_vector<Index> found(seekers.size(), none);
    const auto look = [&](const size_t i) { found[i] = refuge(life, row, state, seekers[i]); };
    if (seekers.size() >= side_by_side)
        life.team.each(seekers.size(), look);
    else
        for (size_t i = 0; i < seekers.size(); ++i)
            look(i);
    // One after another they take the room there is: who comes second looks again.
    for (size_t i = 0; i < seekers.size(); ++i)
    {
        if (found[i] != none && s.companies[seekers[i]].goal != found[i] && full(life, found[i]))
            look(i);
        hide(life, hazard, seekers[i], found[i]);
    }
    wake(life, none, true);
}

// ---- what it does ---------------------------------------------------------------------------------------------------

void rage(Life& life, const u8 hazard)
{
    const Hazard& row = life.r.hazards[hazard];
    HazardState& state = life.s.hazards[hazard];
    state.phase = HazardPhase::Rages;
    state.last = life.s.now;
    if (state.level < life.m.levels.size())
        state.until = level_ends(life, row, state, state.level);
    for (size_t i = 0; i < life.m.levels.size(); ++i)
        life.at(level_ends(life, row, state, Index(i)), EventKind::HazardAt, hazard, 0, u16(i));
    life.at(last_ends(life, row, state) + 1, EventKind::Hazard, hazard);
}

// How much of it reaches him where he is, thousandths.
s32 exposure(const Life& life, const Hazard& row, const Index company)
{
    const Company& c = life.s.companies[company];
    const Company& there = ahead_of(life.s, c);
    if (shelters(life, there))
        return 0;
    if (there.way != Way::Walks && there.place < life.m.places.size() &&
        life.m.places[there.place].kinds & (Kinds::Base | Kinds::Camp | Kinds::Outpost))
        return measures(life).under_a_roof;
    return choice::shelter(life, company, row.length) != none ? measures(life).ran_for_it : whole;
}

// What he wears goes with his rank.
s32 frailty(const Life& life, const Person& person)
{
    const s32 ill = 100 - std::min<s32>(person.health, 100);
    return part(measures(life).suit[std::min<u32>(person.step, Limits::steps - 1)],
        s64(whole) + ill * g_emissions->frailty);
}

bool may_turn(const Life& life, const Hazard& row, const HazardState& state, const u8 community)
{
    const u8 into = life.r.communities[community].turns_into;
    if (into >= life.s.populations.size() || state.turned >= row.most_turned)
        return false;
    const Population& turned = life.s.populations[into];
    return u32(turned.alive) <= u32(turned.start) + row.turned_above_start;
}

// Whoever is an object is left to the scripts: they see who stands under a roof.
void take(Life& life, const u8 hazard, const Index level)
{
    State& s = life.s;
    const Hazard& row = life.r.hazards[hazard];
    HazardState& state = s.hazards[hazard];
    if (!harmful(row) || under_ground(life, level))
        return;
    struct Caught
    {
        Index person = none;
        Serial serial = nobody;
        s32 share = 0;
    };
    xr_vector<Caught> caught;
    for (size_t i = 0; i < s.companies.size(); ++i)
    {
        const Company& c = s.companies[i];
        if (!ours(life, c) || c.flags & (Flags::Protected | Flags::Online) || level_of(life, c) != level)
            continue;
        const s32 share = exposure(life, row, Index(i));
        if (!share)
            continue;
        for (Index p = c.first; p != none; p = s.people[p].next)
            if (s.people[p].freedom < Freedom::Tethered && s.people[p].community < life.communities() &&
                !life.r.communities[s.people[p].community].spared)
                caught.push_back({p, s.people[p].serial, share});
    }
    for (const Caught& one : caught)
    {
        Person& person = s.people[one.person];
        if (!person.alive() || person.serial != one.serial || person.company == none)
            continue;
        const Company& c = s.companies[person.company];
        const Index place = c.place, vertex = c.vertex;
        const s32 share = part(one.share, frailty(life, person));
        Dice dice = life.dice(person);
        if (dice.chance(part(row.harm, share)))
        {
            if (may_turn(life, row, state, person.community) && dice.chance(row.turns))
                state.turned = u8(state.turned + people::turn(life, one.person));
            else if (people::die(life, one.person, Cause::Hazard, nobody, place, vertex, c.count > 1))
                state.dead = u16(state.dead + 1);
        }
        else if (dice.chance(part(row.hurts, share)))
            people::wound(life, one.person, Cause::Hazard, nobody, place, vertex);
    }
}

bool enemy_beside(const Life& life, const Index company)
{
    const Company& c = life.s.companies[company];
    bool found = false;
    places::each_at(life.s, life.m, c.place, [&](const Index i, const Company& other) {
        found = found || (i != company && other.family == none8 && frame::hostile(life, c, other));
    });
    return found;
}

// Out into the open again: of one level, or of all when it was called off.
void release(Life& life, const u8 hazard, const Index level)
{
    State& s = life.s;
    xr_vector<Index> hidden;
    for (size_t i = 0; i < s.companies.size(); ++i)
    {
        Company& c = s.companies[i];
        if (c.way == Way::Gone || c.hazard != hazard || (level != none && level_of(life, c) != level))
            continue;
        c.hazard = none8;
        c.flags = u16(c.flags & ~Flags::Hides);
        if (ours(life, c) && !(c.flags & (Flags::Led | Flags::Resident | Flags::Captive)) && c.way != Way::Fights)
            hidden.push_back(Index(i));
    }
    xr_vector<Index> choose;
    for (const Index i : hidden)
    {
        // Who has not come as far needs the shelter no more; who has slept beside his enemy goes first.
        const Company& c = s.companies[i];
        if (c.way == Way::Stays && c.place != none && (c.place == c.home || !enemy_beside(life, i)))
            choose.push_back(i);
        else if (c.goal == none || c.goal != c.home)
            companies::go_home(life, i);
    }
    companies::next(life, choose);
    wake(life, level, false);
}

void pass(Life& life, const u8 hazard, const Index level)
{
    const Hazard& row = life.r.hazards[hazard];
    HazardState& state = life.s.hazards[hazard];
    state.levels_done = u16(state.levels_done + 1);
    take(life, hazard, level);
    if (row.fills_fields)
    {
        const Level& where = life.m.levels[level];
        for (u32 i = 0; i < where.places; ++i)
            if (const Index field = Index(where.first_place + i); life.m.places[field].kinds & Kinds::Field)
                goods::fill(life, field);
    }
    release(life, hazard, level);
    if (row.driven > 0 || row.migrating > 0)
        beasts::wave(life, level, hazard);
}

// ---- the next one ---------------------------------------------------------------------------------------------------

void expect(Life& life, const u8 hazard, const Time at)
{
    HazardState& state = life.s.hazards[hazard];
    state.phase = HazardPhase::Quiet;
    state.hour = at;
    state.next = never;
    state.until = 0;
    state.followed = false;
    state.level = life.s.player.level;
    if (at != never)
        life.at(announced(life, life.r.hazards[hazard], state), EventKind::Hazard, hazard);
}

void finish(Life& life, const u8 hazard)
{
    State& s = life.s;
    const Hazard& row = life.r.hazards[hazard];
    HazardState& state = s.hazards[hazard];
    state.phase = HazardPhase::Over;
    state.hour = never;
    state.until = 0;
    state.followed = false;
    const u32 entry = journal::write(life, {.kind = row.emission ? EntryKind::Emission : EntryKind::Storm,
        .cause = Cause::Hazard, .weight = u8(measures(life).weight), .about = hazard, .flags = EntryFlags::Seen,
        .amount = s32(state.dead) + state.turned});
    // Everybody has seen it: no board waits for whoever would bring the word.
    for (size_t i = 0; i < s.places.size(); ++i)
        if (s.places[i].stay && std::ranges::find(s.places[i].board, entry) == std::end(s.places[i].board))
            places::know(life, Index(i), entry);
    // Whoever has fled to a level where it was over by then comes out now.
    if (std::ranges::any_of(s.companies, [&](const Company& c) { return c.way != Way::Gone && c.hazard == hazard; }))
        release(life, hazard, none);
    if (const Time at = state.next; at != never)
        expect(life, hazard, at);
}

void call_off(Life& life, const u8 hazard)
{
    expect(life, hazard, never);
    release(life, hazard, none);
}

void ended_here(Life& life, const u8 hazard)
{
    const Hazard& row = life.r.hazards[hazard];
    HazardState& state = life.s.hazards[hazard];
    if (state.level >= life.m.levels.size() || life.s.now >= state.until ||
        (!state.followed && life.s.now < level_begins(life, row, state, state.level)))
        return;
    state.followed = false;
    state.until = life.s.now;
    life.at(state.until, EventKind::HazardAt, hazard, 0, state.level);
    life.at(last_ends(life, row, state) + 1, EventKind::Hazard, hazard);
}
} // namespace

void told(Life& life, const fact::Emission& fact)
{
    const u8 hazard = fact.hazard;
    const Hazard& row = life.r.hazards[hazard];
    HazardState& state = life.s.hazards[hazard];
    const Time now = life.s.now;
    const bool rages = state.phase == HazardPhase::Rages;
    // The core lets it happen at its true hour, in a leap too; the scripts may come to the same one a little later.
    const auto had = [&](const Time at) {
        return state.last && at != never && s64(at) < s64(state.last) + row.warning + row.length + 2 * s64(row.spread);
    };
    switch (fact.phase)
    {
    case HazardPhase::Quiet:
        if (had(fact.hour))
            break;
        if (rages)
        {
            if (state.followed)
                ended_here(life, hazard);
            state.next = fact.hour;
        }
        else if (fact.hour == state.hour)
            break;
        else if (state.phase != HazardPhase::Warned)
            expect(life, hazard, fact.hour);
        else if (fact.hour != never &&
            s64(fact.hour) < s64(now) + g_emissions->shifted_by * s64(row.warning) + row.spread)
        {
            // A little earlier or later: nobody leaves his shelter for that.
            state.hour = fact.hour;
            life.at(first_begins(life, row, state), EventKind::Hazard, hazard);
        }
        else
        {
            call_off(life, hazard);
            expect(life, hazard, fact.hour);
        }
        break;

    case HazardPhase::Warned:
    {
        const Time at = fact.hour != never ? std::max(fact.hour, now) : now + row.warning;
        if (rages || had(at) || (state.phase == HazardPhase::Warned && state.hour == at))
            break;
        state.hour = at;
        if (state.phase == HazardPhase::Warned)
            life.at(first_begins(life, row, state), EventKind::Hazard, hazard);
        else
            warn(life, hazard);
        break;
    }

    case HazardPhase::Rages:
        if (!rages)
        {
            if (had(now))
                break;
            state.hour = now;
            if (state.phase != HazardPhase::Warned)
                warn(life, hazard);
            state.level = life.s.player.level;
            rage(life, hazard);
        }
        // From here on the scripts say when it is over on the player's level.
        if (state.level == life.s.player.level && state.level < life.m.levels.size() && !state.followed &&
            now < state.until)
        {
            state.followed = true;
            // (Its end is dated once for each hour: an event of the same one twice would do its harm twice.)
            if (const Time until = now + std::max(measures(life).scripts_silent, row.length); until != state.until)
            {
                state.until = until;
                life.at(state.until, EventKind::HazardAt, hazard, 0, state.level);
                life.at(last_ends(life, row, state) + 1, EventKind::Hazard, hazard);
            }
        }
        break;

    case HazardPhase::Over:
        if (rages)
            ended_here(life, hazard);
        else if (state.phase == HazardPhase::Warned)
            call_off(life, hazard);
        break;
    }
}

void phase(Life& life, const u8 hazard, const u16 level)
{
    if (hazard >= life.s.hazards.size())
        return;
    const Hazard& row = life.r.hazards[hazard];
    const HazardState& state = life.s.hazards[hazard];
    const Time now = life.s.now;
    if (level != none)
    {
        if (state.phase == HazardPhase::Rages && level < life.m.levels.size() &&
            now == level_ends(life, row, state, level))
            pass(life, hazard, level);
        return;
    }
    switch (state.phase)
    {
    case HazardPhase::Quiet:
        if (state.hour != never && now >= announced(life, row, state))
            warn(life, hazard);
        break;
    case HazardPhase::Warned:
        if (now >= first_begins(life, row, state))
            rage(life, hazard);
        break;
    case HazardPhase::Rages:
        if (now > last_ends(life, row, state))
            finish(life, hazard);
        break;
    case HazardPhase::Over: break;
    }
}

bool raging(const Life& life, const Index level)
{
    if (level >= life.m.levels.size())
        return false;
    for (u32 i = 0; i < life.s.hazards.size(); ++i)
        if (harmful(life.r.hazards[i]) && goes_on(life, i, level))
            return !under_ground(life, level);
    return false;
}

Time over(const Life& life, const Index level)
{
    Time last = life.s.now;
    if (level >= life.m.levels.size() || under_ground(life, level))
        return last;
    for (u32 i = 0; i < life.s.hazards.size(); ++i)
    {
        const Hazard& row = life.r.hazards[i];
        const HazardState& state = life.s.hazards[i];
        if (!harmful(row) || !goes_on(life, i, level))
            continue;
        // While the scripts have it nobody knows its end: as long as such a thing goes on.
        const Time end = level == state.level && state.followed ?
            std::max(level_begins(life, row, state, level) + row.length, life.s.now + minute) :
            level_ends(life, row, state, level);
        last = std::max(last, end);
    }
    return last;
}
} // namespace life::hazards
