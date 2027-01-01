// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Persons (LIFE.md, 6 and 5). Who somebody is follows from the seed of the world, his serial and what the game says of
// him; what becomes of him afterwards follows from entries of the journal. Life is left through this file alone.

#include "stdafx.h"
#include "Systems.h"

namespace life::people
{
namespace
{
namespace Evidence = fact::Evidence;

// configs\engine\life_people.ltx
struct People
{
    std::array<s32, Limits::steps * 2> days_here;
    Ivector2 shift, dressings, meals, rounds, profile, differs, people_within, hurt_again, hurt, kill_rank,
        dream_within;
    s32 needs_met, needs_met_new, name_part, name_most, courage_by_step, courage_by_panic, people_even, people_part,
        loyalty_by_step, diligence, diligence_by_step, pay_by_greed, no_dressing, hurt_least, fear, robs_from,
        robs_by_greed, saw, heard, tie_part, hates_part, avenges_from, avenges_by_loyalty, avenges_by_courage,
        centre, dream_changes;
    s64 wounded_supplies;
    Time fresh, tired_after;
    u8 afraid_steps, afraid_people;
    u32 wounds_most, wounds_tired;

    void Read(const Tuning::Section& in)
    {
        in(days_here, "days_here", 0, 3600);
        in(shift, "shift", -100, 100);
        in(dressings, "dressings", 0, 1000);
        in(meals, "meals", 0, 1000);
        in(rounds, "rounds", 0, 10000);
        in(needs_met, "needs_met", 0);
        in(needs_met_new, "needs_met_new", 0);
        in(profile, "profile", -1000, 1000);
        in(differs, "differs", -1000, 1000);
        in(name_part, "name_part", 1);
        in(name_most, "name_most", 0);
        in(courage_by_step, "courage_by_step");
        in(courage_by_panic, "courage_by_panic");
        in(people_even, "people_even");
        in(people_part, "people_part", 1);
        in(people_within, "people_within", -1000, 1000);
        in(loyalty_by_step, "loyalty_by_step");
        in(diligence, "diligence");
        in(diligence_by_step, "diligence_by_step");
        in(wounded_supplies, "wounded_supplies", 1);
        in(pay_by_greed, "pay_by_greed", 0, 10);
        in(no_dressing, "no_dressing", -1000, 0);
        in(hurt_again, "hurt_again", 0, 100);
        in(hurt, "hurt", 1, 100);
        in(hurt_least, "hurt_least", 1, 100);
        in(fear, "fear", 0);
        in(kill_rank, "kill_rank", -100000, 100000);
        in(robs_from, "robs_from");
        in(robs_by_greed, "robs_by_greed", 0);
        read_time(in, fresh, "fresh", minute);
        in(saw, "saw", 0);
        in(heard, "heard", 0);
        in(tie_part, "tie_part", 1);
        in(hates_part, "hates_part", 1);
        in(avenges_from, "avenges_from");
        in(avenges_by_loyalty, "avenges_by_loyalty");
        in(avenges_by_courage, "avenges_by_courage");
        in(afraid_steps, "afraid_steps");
        in(afraid_people, "afraid_people");
        in(centre, "centre");
        in(dream_changes, "dream_changes");
        in(dream_within, "dream_within", 0, 1000);
        in(wounds_most, "wounds_most");
        in(wounds_tired, "wounds_tired");
        read_time(in, tired_after, "tired_after", day);
    }
};
const Tuning::Table<People> g_people{"engine_life_people"};

constexpr u16 no_script = Flags::Held | Flags::Asked | Flags::Protected | Flags::Player | Flags::Foreign;

[[nodiscard]] const PeopleMeasures& measures(const Life& life) { return life.r.measures.people; }
[[nodiscard]] Time before(const Time now, const Time by) { return now > by ? now - by : 0; }
void more(u16& counter, const u32 by = 1) { counter = u16(std::min<u32>(counter + by, 0xffff)); }
[[nodiscard]] u32 low(const u32 both) { return both & 0xffff; }
[[nodiscard]] u32 high(const u32 both) { return both >> 16; }
[[nodiscard]] u32 packed(const u32 first, const u32 second)
{
    return std::min<u32>(first, 0xffff) | std::min<u32>(second, 0xffff) << 16;
}

[[nodiscard]] u32 pooled(Life& life, const xr_string& words)
{
    if (words.empty())
        return 0;
    const u32 at = u32(life.s.text.size());
    life.s.text.insert(life.s.text.end(), words.c_str(), words.c_str() + words.size() + 1);
    return at;
}

[[nodiscard]] u32 sum_of(const xr_string& words) { return words.empty() ? 0 : crc32(words.data(), u32(words.size())); }

[[nodiscard]] const Community* community_of(const Life& life, const Person& person)
{
    return person.community < life.communities() ? &life.r.communities[person.community] : nullptr;
}

[[nodiscard]] const Company* company_of(const Life& life, const Person& person)
{
    return person.company < life.s.companies.size() ? &life.s.companies[person.company] : nullptr;
}

[[nodiscard]] bool household(const Life& life, const Person& person)
{
    const Company* company = company_of(life, person);
    return company && company->flags & Flags::Household;
}

struct Spot
{
    Index place = none, vertex = none;
};

[[nodiscard]] Spot spot_of(const Life& life, const Person& person)
{
    const Company* company = company_of(life, person);
    return company ? Spot{company->place, company->vertex} : Spot{};
}

void counted(Life& life, const u8 community, const s32 by)
{
    if (community < life.s.populations.size())
        life.s.populations[community].alive = u16(std::clamp(s32(life.s.populations[community].alive) + by, 0, 0xffff));
}

// Where somebody lives who may not be moved: no stake of a war.
void homes(Life& life, const Index place)
{
    if (place >= life.s.places.size())
        return;
    u8& flags = life.s.places[place].flags;
    const bool any = std::ranges::any_of(life.s.people, [&](const Person& person) {
        return person.alive() && person.home == place && person.freedom >= Freedom::Tethered;
    });
    flags = u8(any ? flags | PlaceFlags::Homes : flags & ~PlaceFlags::Homes);
}

// No cause of the simulation touches him; a script and the player are always obeyed.
[[nodiscard]] bool spared(const Life& life, const Index person, const Cause cause)
{
    if (cause == Cause::Script || cause == Cause::Player)
        return false;
    const Person& who = life.s.people[person];
    const u16 evidence = life.s.pasts[person].evidence;
    const Company* company = company_of(life, who);
    if (evidence & Evidence::MayNotDie || (company && company->flags & Flags::Protected))
        return true;
    return who.freedom >= Freedom::Tethered && !(evidence & Evidence::MayDie);
}

[[nodiscard]] u8 marks_of(const u16 evidence, const bool online)
{
    u32 marks = Marks::Alive;
    marks |= evidence & Evidence::Leads ? Marks::Leads : 0;
    marks |= evidence & Evidence::Radio ? Marks::Radio : 0;
    marks |= evidence & Evidence::Serves ? Marks::Service : 0;
    marks |= evidence & Evidence::Lame ? Marks::Lame : 0;
    marks |= online ? Marks::Online : 0;
    return u8(marks);
}

// ---- who he is ------------------------------------------------------------------------------------------------------

[[nodiscard]] u8 drawn_origin(const Life& life, Dice& dice, const u8 community, const u8 step)
{
    s32 weights[none8]{};
    const u32 count = std::min<u32>(u32(life.r.origins.size()), none8);
    for (u32 i = 0; i < count; ++i)
    {
        const Origin& row = life.r.origins[i];
        if (step >= row.least_step && step <= row.most_step && row.communities & community_bit(community))
            weights[i] = row.weight;
    }
    const u32 drawn = dice.among(std::span<const s32>(weights, count));
    return drawn < count ? u8(drawn) : none8;
}

[[nodiscard]] u8 drawn_calling(const Life& life, Dice& dice, const u8 community, const u8 step)
{
    if (community >= life.communities())
        return none8;
    s32 shares[Limits::callings]{};
    const u32 count = std::min<u32>(u32(life.r.callings.size()), Limits::callings);
    for (u32 i = 0; i < count; ++i)
    {
        const Calling& row = life.r.callings[i];
        if (step >= row.least_step && step <= row.most_step && !row.leads)
            shares[i] = life.r.communities[community].callings[i];
    }
    const u32 drawn = dice.among(std::span<const s32>(shares, count));
    return drawn < count ? u8(drawn) : none8;
}

// The passage he stands at, or one of those his people come by.
[[nodiscard]] Index drawn_source(const Life& life, Dice& dice, const u8 community, const Index vertex)
{
    u32 count = 0;
    Index drawn = none;
    for (size_t i = 0; i < life.m.places.size(); ++i)
    {
        const Place& place = life.m.places[i];
        if (!(place.kinds & Kinds::Source) || (place.sources && !(place.sources & community_bit(community))))
            continue;
        if (vertex != none && place.vertex == vertex)
            return Index(i);
        if (!dice.below(++count))
            drawn = Index(i);
    }
    return drawn;
}

// Two men of one profile differ, and both are what their rank, their name and their people make of them.
void draw_traits(const Life& life, Person& person, Dice& dice, const fact::PersonHere& here, const u8 origin)
{
    const People& m = *g_people;
    const s32 step = person.step, name = std::clamp(here.reputation / m.name_part, -m.name_most, m.name_most);
    const Community* community = community_of(life, person);
    s32 bent[Limits::traits]{};
    bent[u32(Trait::Courage)] = step * m.courage_by_step - here.panic * m.courage_by_panic / 5 + (community ?
        std::clamp((community->breaks_at - m.people_even) / m.people_part, m.people_within.x, m.people_within.y) : 0);
    bent[u32(Trait::Greed)] = -name;
    bent[u32(Trait::Loyalty)] = name + step * m.loyalty_by_step;
    bent[u32(Trait::Diligence)] = step * m.diligence_by_step + m.diligence;
    for (u32 i = 0; i < Limits::traits; ++i)
    {
        const s32 of_origin = origin < life.r.origins.size() ? life.r.origins[origin].traits[i] : 0;
        s32 drawn = roll(dice, m.profile);
        drawn += roll(dice, m.differs);
        drawn += bent[i] + of_origin;
        person.traits[i] = s8(std::clamp<s32>(here.said_traits >> i & 1 ? here.traits[i] : drawn, -100, 100));
    }
}

// Somebody met badly hurt needs time and help like one the core has wounded.
void lies_hurt(Life& life, Person& p)
{
    if (p.health >= measures(life).hurt_below || p.wounded(life.s.now) || p.freedom == Freedom::Fixed)
        return;
    p.well = life.s.now + life.r.limit.wound;
    life.at(p.well, EventKind::Wound, p.serial);
}

[[nodiscard]] bool dreams(const Life& life, const Person& person);
void begin_dream(Life& life, Index person, Index company);

// Fills the record of a row that has none. Its company, if it has one, stays as it is.
void begin(Life& life, const Index person, const fact::PersonHere& here, const bool newcomer)
{
    State& s = life.s;
    const Rules& r = life.r;
    Person& p = s.people[person];
    Past& past = s.pasts[person];
    const Index at = s.company_of(here.squad);
    const Company* company = at == none ? nullptr : &s.companies[at];

    p.serial = s.next_serial++;
    p.object = here.object;
    p.community = here.community;
    p.rank = here.rank;
    p.step = r.step_of(here.rank);
    p.health = std::clamp<u8>(here.health, 1, 100);
    p.purse = here.purse;
    p.home = here.home < s.places.size() ? here.home : company ? company->home : none;
    p.freedom = freedom(here.evidence, company && company->flags & Flags::Household);
    p.marks = marks_of(here.evidence, here.online);

    past.evidence = here.evidence;
    past.name = pooled(life, here.name);
    past.profile = pooled(life, here.profile);
    past.successor = pooled(life, here.succession);
    past.section_crc = here.section;
    past.name_crc = sum_of(here.name);

    Dice dice = life.dice(p);
    past.origin = drawn_origin(life, dice, p.community, p.step);
    draw_traits(life, p, dice, here, past.origin);
    p.calling = here.calling < r.callings.size() ? here.calling : drawn_calling(life, dice, p.community, p.step);
    p.shift = s8(roll(dice, g_people->shift));
    if (!dice.below(measures(life).night_owls) && !(p.marks & Marks::Service))
        p.marks = u8(p.marks | Marks::NightOwl);

    // The past: how long he has been here, by which way he came, what he knows best.
    const bool fresh = newcomer || here.evidence & Evidence::Newborn;
    const s32* const ago = &g_people->days_here[std::min<u32>(p.step, Limits::steps - 1) * 2];
    const Time days_ago = Time(dice.between(ago[0], ago[1])), moment = dice.below(day);
    past.entered = fresh ? s.now : before(s.now, days_ago * day + moment);
    past.came_by = drawn_source(life, dice, p.community, fresh && company ? company->vertex : none);
    past.left_home = p.home != none ? p.home : company ? company->place : none;
    past.places = past.left_home != none;
    const u32 dressings = u32(roll(dice, g_people->dressings)), meals = u32(roll(dice, g_people->meals)),
              rounds = u32(roll(dice, g_people->rounds));
    past.loads[0] = packed(0, dressings);
    past.loads[1] = packed(meals, rounds);

    // Who has just come is rested and fed; the others are anywhere in their day.
    const s32 met = fresh ? g_people->needs_met_new : g_people->needs_met;
    for (u32 i = 0; i < Limits::needs; ++i)
        p.met[i] = before(s.now, dice.below(u32(std::max(part(r.needs_period[i], met), 1))));
    lies_hurt(life, p);
    life.entered_person(person);
    counted(life, p.community, 1);
    if (p.freedom >= Freedom::Tethered && p.home != none)
        s.places[p.home].flags = u8(s.places[p.home].flags | PlaceFlags::Homes);
    if (dreams(life, p))
        begin_dream(life, person, at);
}

// ---- who is no more here --------------------------------------------------------------------------------------------

// Keeps his name for whoever speaks of him; the journal lets it go with the last entry (journal::clear).
void departs(Life& life, const Index person, const u32 entry)
{
    State& s = life.s;
    const Departed row{s.people[person].serial, s.pasts[person].name, entry};
    const auto at = std::ranges::lower_bound(s.departed, row.serial, {}, &Departed::serial);
    if (at != s.departed.end() && at->serial == row.serial)
        *at = row;
    else
        s.departed.insert(at, row);
}

// The record ends: his seat, his place in the company, the count of his people, the finder. The row is free.
void release(Life& life, const Index person)
{
    State& s = life.s;
    days::vacate(s, s.people[person]);
    if (const Index company = s.people[person].company; company != none)
        companies::remove(life, company, person);
    Person& p = s.people[person];
    counted(life, p.community, -1);
    if (p.object < s.person_by_object.size() && s.person_by_object[p.object] == person)
        s.person_by_object[p.object] = none;
    const u8 generation = p.generation;
    const Index home = p.freedom >= Freedom::Tethered ? p.home : none;
    p = {};
    p.generation = generation;
    s.pasts[person] = {};
    homes(life, home);
}

// A trade, a craft or the word over others, which somebody else may take up.
[[nodiscard]] bool has_role(const Life& life, const Person& person, const Past& past)
{
    if (person.home == none)
        return false;
    if (person.marks & Marks::Service || past.successor)
        return true;
    return person.calling < life.r.callings.size() &&
        (life.r.callings[person.calling].service || life.r.callings[person.calling].leads);
}

// Whether his company keeps the ground he fell on: in a fight, as long as it has lost no more than the others.
[[nodiscard]] bool holds_ground(const Life& life, const Index company)
{
    const State& s = life.s;
    if (s.companies[company].way != Way::Fights)
        return true;
    for (const Fight& fight : s.fights)
        for (u32 side = 0; side < 2; ++side)
        {
            if (!std::ranges::contains(fight.sides[side], company))
                continue;
            u64 left[2]{};
            for (u32 i = 0; i < 2; ++i)
                for (const Index one : fight.sides[i])
                    left[i] += one < s.companies.size() ? s.companies[one].count : 0;
            return left[side] * fight.began_with[1 - side] >= left[1 - side] * fight.began_with[side];
        }
    return false;
}

// His comrades take rounds and dressings; a greedy one takes the rest too, and who liked the dead does not forget it.
void inherit(Life& life, const Index person)
{
    State& s = life.s;
    const Index company = s.people[person].company;
    if (company == none || s.companies[company].count < 2 || !holds_ground(life, company))
        return;
    Index heir = companies::leader(s, s.companies[company]);
    if (heir == person || heir == none || s.people[heir].wounded(s.now))
        for (heir = s.companies[company].first; heir != none; heir = s.people[heir].next)
            if (heir != person && !s.people[heir].wounded(s.now))
                break;
    if (heir == none)
        return;
    const Past& dead = s.pasts[person];
    Past& past = s.pasts[heir];
    const s32 greed = trait(s.people[heir], Trait::Greed);
    const bool robs = low(dead.loads[0]) && greed > g_people->robs_from &&
        life.dice(s.people[heir]).chance(greed * g_people->robs_by_greed);
    past.loads[0] = packed(low(past.loads[0]) + (robs ? low(dead.loads[0]) : 0),
        high(past.loads[0]) + high(dead.loads[0]));
    past.loads[1] = packed(low(past.loads[1]) + low(dead.loads[1]), high(past.loads[1]) + high(dead.loads[1]));
    if (!robs)
        return;
    for (Index i = s.companies[company].first; i != none; i = s.people[i].next)
        if (i != person && i != heir && read::tie(s, i, s.people[person].serial) >= measures(life).friendship)
            tie(life, i, s.people[heir].serial, TieKind::Foe, g_ties->dead_robbed);
}

// ---- the dream ------------------------------------------------------------------------------------------------------

[[nodiscard]] bool dreams(const Life& life, const Person& person)
{
    const Community* community = community_of(life, person);
    return community && community->speaks && community->needs && person.freedom < Freedom::Tethered;
}

[[nodiscard]] const Dream* dream_of(const Life& life, const Index person)
{
    const u8 row = life.s.pasts[person].dream;
    return row < life.r.dreams.size() ? &life.r.dreams[row] : nullptr;
}

[[nodiscard]] u32 price_of_dream(const Life& life, const Person& person, const Dream& row)
{
    s64 money = s64(std::max(row.amount, 0)) << (person.step > row.least_step ? person.step - row.least_step : 0);
    if (row.aim == Dream::Aim::Savings)
        if (const Community* community = community_of(life, person))
            money = money * std::max(community->dream_savings, 0) / whole;
    return u32(std::min<s64>(money, 0x3fffffff));
}

// Of those he could look for: somebody of his own people, or of whom he has no quarrel with, who goes with others.
[[nodiscard]] Serial drawn_person(const Life& life, Dice& dice, const Index seeker, const Index company)
{
    const State& s = life.s;
    const Person& p = s.people[seeker];
    u32 count = 0;
    Serial drawn = nobody;
    for (size_t i = 0; i < s.people.size(); ++i)
    {
        const Person& other = s.people[i];
        if (i == seeker || !other.alive() || (company != none && other.company == company) ||
            other.community >= life.communities() || !life.r.communities[other.community].speaks ||
            frame::hostile(life, p.community, other.community))
            continue;
        if (!dice.below(++count))
            drawn = other.serial;
    }
    return drawn;
}

[[nodiscard]] u8 drawn_faction(const Life& life, Dice& dice, const Person& person)
{
    u32 count = 0;
    u8 drawn = none8;
    for (u32 i = 0; i < life.communities(); ++i)
        if (i != person.community && life.r.communities[i].joins & community_bit(person.community) &&
            life.s.populations[i].alive && !dice.below(++count))
            drawn = u8(i);
    return drawn;
}

[[nodiscard]] u32 drawn_region(const Life& life, Dice& dice, const Person& person)
{
    const Index own = person.home < life.m.places.size() ? life.m.places[person.home].region : none;
    u32 count = 0, drawn = none;
    for (u32 i = 0; i < life.m.regions.size(); ++i)
        if (i != own && !dice.below(++count))
            drawn = i;
    return drawn;
}

// Whether the frame lets him dream of it at all.
[[nodiscard]] bool may_dream(const Life& life, const Person& person, const Dream& row)
{
    const Community& community = life.r.communities[person.community];
    const u8 leaving = life.r.outing(OutingKind::Leaving);
    if (person.step < row.least_step || person.step > row.most_step)
        return false;
    if (row.leaves && (leaving == none8 || community.acts[leaving] == May::Never))
        return false;
    switch (row.aim)
    {
    case Dream::Aim::Centre: return community.reach == Reach::Anywhere;
    case Dream::Aim::Region: return community.reach >= Reach::Near && life.m.regions.size() > 1;
    default: return true;
    }
}

// What exactly he dreams of, beside what he has now. False when there is nothing of the kind for him.
bool takes_dream(Life& life, const Index person, const Index company, const u8 row, Dice& dice)
{
    State& s = life.s;
    const Person& p = s.people[person];
    u32 object = 0;
    switch (life.r.dreams[row].aim)
    {
    case Dream::Aim::Savings:
    case Dream::Aim::Kit:
    case Dream::Aim::Debt:
        object = price_of_dream(life, p, life.r.dreams[row]) + std::min<u32>(p.purse, 0x3fffffff);
        break;
    case Dream::Aim::Faction:
        if (object = drawn_faction(life, dice, p); object == none8)
            return false;
        break;
    case Dream::Aim::Person:
        if (object = drawn_person(life, dice, person, company); object == nobody)
            return false;
        break;
    case Dream::Aim::Region:
        if (object = drawn_region(life, dice, p); object == none)
            return false;
        break;
    case Dream::Aim::Centre: break;
    }
    Past& past = s.pasts[person];
    past.dream = row;
    past.dream_object = object;
    past.dream_day = u16(day_of(s.now));
    return true;
}

// `company` is his, which he may not have entered yet.
void begin_dream(Life& life, const Index person, const Index company)
{
    State& s = life.s;
    Person& p = s.people[person];
    Past& past = s.pasts[person];
    past.dream = none8;
    past.dream_object = 0;
    past.dream_day = u16(day_of(s.now));

    s32 weights[none8]{};
    const u32 count = std::min<u32>(u32(life.r.dreams.size()), none8);
    for (u32 i = 0; i < count; ++i)
        weights[i] = may_dream(life, p, life.r.dreams[i]) ? life.r.dreams[i].weight : 0;
    Dice dice = life.dice(p);
    const u32 drawn = dice.among(std::span<const s32>(weights, count));
    if (drawn < count)
        takes_dream(life, person, company, u8(drawn), dice);
}

[[nodiscard]] bool came_true(const Life& life, const Index person, const Dream& row)
{
    const State& s = life.s;
    const Person& p = s.people[person];
    const Past& past = s.pasts[person];
    const Company* company = company_of(life, p);
    const bool stays = company && company->way == Way::Stays && company->place < life.m.places.size();
    const Index place = stays ? company->place : none;
    const Index level = place == none ? none : life.m.places[place].level;
    switch (row.aim)
    {
    case Dream::Aim::Savings:
    case Dream::Aim::Debt: return p.purse >= past.dream_object;
    // (Bought where things are sold, and never before the eyes of the player.)
    case Dream::Aim::Kit:
        return p.purse >= past.dream_object && !(p.marks & Marks::Online) && place != none &&
            life.m.places[place].kinds & Kinds::Base && places::friendly(life, p.community, place);
    case Dream::Aim::Faction: return p.community == past.dream_object;
    case Dream::Aim::Person:
    {
        const Index other = s.person(past.dream_object);
        const Company* theirs = other == none ? nullptr : company_of(life, s.people[other]);
        return place != none && theirs && theirs->way == Way::Stays && theirs->place == place;
    }
    case Dream::Aim::Centre:
        return level < life.m.levels.size() && life.m.levels[level].from_centre <= g_people->centre;
    case Dream::Aim::Region:
        return place != none && life.m.places[place].region == past.dream_object && past.places >= row.amount;
    }
    return false;
}

void pays(Life& life, const Index person, const u32 money)
{
    Person& p = life.s.people[person];
    const u32 paid = std::min({p.purse, money, u32(most_money)});
    p.purse -= paid;
    life.intend_person(person, intent::Purse{-s32(paid)});
}

// It has come about: told, paid for, and over. Nobody changes his company by it.
void fulfil(Life& life, const Index person, const Dream& row)
{
    State& s = life.s;
    const u32 object = std::exchange(s.pasts[person].dream_object, 0u);
    const Serial serial = s.people[person].serial;
    s.pasts[person].dream = none8;
    s.pasts[person].homeward = row.leaves;

    const u32 price = std::min(price_of_dream(life, s.people[person], row), object);
    Serial whom = nobody;
    switch (row.aim)
    {
    case Dream::Aim::Kit:
        pays(life, person, price);
        life.intend_person(person, intent::Rise{.kit = true});
        break;
    case Dream::Aim::Debt:
        pays(life, person, price);
        if (const auto owed = std::ranges::find_if(s.pasts[person].ties,
                [](const Tie& bond) { return bond.who != nobody && bond.kind == TieKind::Debtor; });
            owed != std::end(s.pasts[person].ties))
        {
            whom = owed->who;
            owed->kind = TieKind::Friend;
            tie(life, person, whom, TieKind::Friend, g_ties->debt_paid);
        }
        if (const Index creditor = s.person(whom); creditor != none)
        {
            tie(life, creditor, serial, TieKind::Friend, g_ties->debt_paid);
            earn(life, creditor, s32(price));
        }
        break;
    case Dream::Aim::Person:
        whom = object;
        tie(life, person, whom, TieKind::Friend, g_ties->found_again);
        if (const Index found = s.person(whom); found != none)
            tie(life, found, serial, TieKind::Friend, g_ties->found_again);
        break;
    default: break;
    }
    const Spot spot = spot_of(life, s.people[person]);
    journal::write(life, {.kind = EntryKind::DreamReached, .weight = g_weights->dream_reached, .place = spot.place,
        .vertex = spot.vertex, .who = serial, .whom = whom, .flags = EntryFlags::Seen});
}

// A company of the faction where he is that would take him; none: he goes on alone.
[[nodiscard]] Index would_take(const Life& life, const Index person, const u8 community)
{
    const State& s = life.s;
    const Person& p = s.people[person];
    const Company* own = company_of(life, p);
    if (!own || own->vertex >= s.first_at.size())
        return none;
    for (Index i = s.first_at[own->vertex]; i < s.companies.size(); i = s.companies[i].beside)
    {
        const Company& company = s.companies[i];
        if (i == p.company || company.community != community || company.place != own->place ||
            company.way != Way::Stays || company.flags & no_script ||
            company.count >= life.r.communities[community].most)
            continue;
        const Index leader = companies::leader(s, company);
        if (leader != none && s.people[leader].step >= p.step)
            return i;
    }
    return none;
}

// ---- entries --------------------------------------------------------------------------------------------------------

// Who killed his friend is looked for: on foot, by one company at a time, and not by those he is far above.
void avenge(Life& life, const Index person, const Serial killer, const s32 bond)
{
    State& s = life.s;
    const Person& p = s.people[person];
    const Company* company = company_of(life, p);
    const s32 loyalty = trait(p, Trait::Loyalty);
    if (!company || loyalty <= measures(life).loyal || bond < g_people->avenges_from || company->way != Way::Stays ||
        company->flags &
            (no_script | Flags::Led | Flags::Household | Flags::Resident | Flags::Awaits | Flags::Captive) ||
        companies::leader(s, *company) != person || std::ranges::contains(s.pursuits, killer, &Pursuit::whom))
        return;
    const u8 search = life.r.outing(OutingKind::Missing);
    if (search == none8 || !frame::may(life, p.company, search))
        return;
    if (killer == the_player)
    {
        if (s.player.step >= p.step + g_people->afraid_steps && company->count < g_people->afraid_people)
            return;
    }
    else
    {
        const Index by = s.person(killer);
        const Company* theirs = by == none ? nullptr : company_of(life, s.people[by]);
        if (!theirs || theirs->community == company->community || frame::respects(life, *company, *theirs))
            return;
    }
    if (life.dice(s.people[person]).chance(loyalty * g_people->avenges_by_loyalty +
            trait(p, Trait::Courage) * g_people->avenges_by_courage))
        journal::pursue(life, p.company, killer);
}

// The dream of somebody who is gone: his grave is an end of the search, the news of his death another.
void lost_object(Life& life, const Index person, const Entry& told, const bool there)
{
    const Dream* row = dream_of(life, person);
    if (!row || row->aim != Dream::Aim::Person || life.s.pasts[person].dream_object != told.who)
        return;
    if (there)
        fulfil(life, person, *row);
    else
        begin_dream(life, person, life.s.people[person].company);
}
} // namespace

bool passive(const EntryKind kind)
{
    switch (kind)
    {
    case EntryKind::Killed:
    case EntryKind::Lost:
    case EntryKind::Wounded:
    case EntryKind::Robbed:
    case EntryKind::Turned:
    case EntryKind::Missing:
    case EntryKind::Unanswered:
    case EntryKind::FoundDead: return true;
    default: return false;
    }
}

// ---- the record -----------------------------------------------------------------------------------------------------

Freedom freedom(const u16 evidence, const bool of_household)
{
    // A word of the data first; of two words the stricter.
    if (evidence & Evidence::SaysFixed)
        return Freedom::Fixed;
    if (evidence & Evidence::SaysTethered)
        return Freedom::Tethered;
    if (evidence & Evidence::SaysHousehold)
        return Freedom::Household;
    if (evidence & Evidence::SaysFree)
        return Freedom::Free;
    if (evidence & (Evidence::Lame | Evidence::Serves))
        return Freedom::Fixed;
    if (evidence & (Evidence::Told | Evidence::Leads))
        return Freedom::Tethered;
    return of_household || evidence & Evidence::Placed ? Freedom::Household : Freedom::Free;
}

Index derive(Life& life, const fact::PersonHere& here, const bool newcomer)
{
    // The number 0 is the player's: he has the first serial and no record.
    if (!here.object || here.object == 0xffff)
        return none;
    const Index person = life.row_for_person();
    if (person != none)
        begin(life, person, here, newcomer);
    return person;
}

void meet(Life& life, const Index person, const fact::PersonHere& here)
{
    State& s = life.s;
    if (person >= s.people.size() || !s.people[person].alive())
        return;
    Person& p = s.people[person];
    Past& past = s.pasts[person];
    if (const u32 name = sum_of(here.name); name && past.name_crc && name != past.name_crc)
    {
        // Another man under the number and the section of one who is gone: he has his place, not his life.
        days::rise(life, person);
        counted(life, p.community, -1);
        const Index company = p.company, next = p.next, home = p.freedom >= Freedom::Tethered ? p.home : none;
        const u8 generation = p.generation;
        p = {};
        p.company = company;
        p.next = next;
        p.generation = u8(generation + 1);
        past = {};
        begin(life, person, here, true);
        homes(life, home);
        if (company != none)
            companies::changed(life, company);
        return;
    }

    p.object = here.object;
    life.entered_person(person);
    // Who leads by the choice of his company goes on leading, unless the data have come to say it of another.
    const bool leads = here.evidence & ~past.evidence & Evidence::Leads;
    const bool changes = leads || (here.community < life.communities() && here.community != p.community);
    enlist(life, person, here.community);
    p.rank = here.rank;
    p.step = life.r.step_of(here.rank);
    p.health = std::clamp<u8>(here.health, 1, 100);
    p.purse = here.purse;
    p.marks = u8((p.marks & (Marks::Leads | Marks::NightOwl | Marks::OnDuty)) |
        (marks_of(here.evidence, here.online) & ~(leads ? 0 : Marks::Leads)));
    if (p.home == none && here.home < s.places.size())
        p.home = here.home;
    past.section_crc = here.section;
    if (xr_strcmp(s.name(past.successor), here.succession.c_str()))
        past.successor = pooled(life, here.succession);
    // What a script holds him by lies above the evidence and stays until it lets him go.
    const bool held = p.freedom > freedom(past.evidence, household(life, p));
    past.evidence = here.evidence;
    set_freedom(life, person, held ? p.freedom : Freedom::Free);
    if (p.company != none && changes)
        companies::changed(life, p.company);
    else if (p.company != none)
        frame::restep(life, p.company);
}

void body(Life& life, const Index person, const fact::Body& now)
{
    State& s = life.s;
    if (person >= s.people.size() || !s.people[person].alive())
        return;
    Person& p = s.people[person];
    p.health = std::clamp<u8>(now.health, 1, 100);
    if (!(p.marks & Marks::Online))
        lies_hurt(life, p);
}

void gained(Life& life, const Index person, const fact::Gained& more)
{
    State& s = life.s;
    if (person >= s.people.size() || !s.people[person].alive())
        return;
    Person& p = s.people[person];
    p.purse = u32(std::clamp<s64>(s64(p.purse) + more.money, 0, most_money));
    if (!more.rank)
        return;
    p.rank = u16(std::clamp<s64>(s64(p.rank) + more.rank, 0, 0xffff));
    p.step = life.r.step_of(p.rank);
    if (p.company != none)
        frame::restep(life, p.company);
}

void enlist(Life& life, const Index person, const u8 community)
{
    State& s = life.s;
    if (person >= s.people.size() || !s.people[person].alive() || community >= life.communities() ||
        s.people[person].community == community)
        return;
    counted(life, s.people[person].community, -1);
    counted(life, community, 1);
    s.people[person].community = community;
}

void set_freedom(Life& life, const Index person, const Freedom wanted)
{
    State& s = life.s;
    if (person >= s.people.size() || !s.people[person].alive())
        return;
    Person& p = s.people[person];
    const Freedom was = p.freedom;
    p.freedom = std::max(wanted, freedom(s.pasts[person].evidence, household(life, p)));
    if ((was >= Freedom::Tethered) != (p.freedom >= Freedom::Tethered))
        homes(life, p.home);
}

// ---- needs, character -----------------------------------------------------------------------------------------------

namespace
{
// After a wound what he carries goes sooner, and who is greedy wants his pay sooner.
[[nodiscard]] s64 period_of(const Life& life, const Person& person, const Need which, const Time at)
{
    s64 period = life.r.needs_period[u32(which)];
    if (which == Need::Supplies && person.wounded(at))
        period /= g_people->wounded_supplies;
    if (which == Need::Pay)
        period -= period * std::max(trait(person, Trait::Greed), 0) * g_people->pay_by_greed / whole;
    return std::max<s64>(period, minute);
}
} // namespace

s32 need(const Life& life, const Person& person, const Need which, const Time at)
{
    const Community* community = community_of(life, person);
    if (community && !community->needs)
        return 0;
    const s64 waited = since(at, person.met[u32(which)]);
    return s32(std::min<s64>(waited * whole / period_of(life, person, which, at), whole));
}

void satisfy(Life& life, Person& person, const Need which, const s32 thousandths)
{
    const Time now = life.s.now;
    const s64 left = std::clamp(need(life, person, which, now) - thousandths, 0, whole);
    person.met[u32(which)] = before(now, Time(left * period_of(life, person, which, now) / whole));
}

s32 trait(const Person& person, const Trait which) { return person.traits[u32(which)]; }

// ---- ties and memories ----------------------------------------------------------------------------------------------

void tie(Life& life, const Index person, const Serial other, const TieKind kind, const s32 change)
{
    State& s = life.s;
    if (person >= s.people.size() || !s.people[person].alive() || other == nobody ||
        other == s.people[person].serial || !change)
        return;
    // Whatever the sign it is told with, a quarrel makes nobody dearer.
    const s32 moved = kind == TieKind::Foe ? -std::abs(change) : change;
    const u16 today = u16(day_of(s.now));
    Tie* mine = nullptr;
    Tie* weakest = nullptr;
    const auto weight = [](const Tie& bond) { return bond.who == nobody ? -1 : std::abs(s32(bond.value)); };
    for (Tie& bond : s.pasts[person].ties)
    {
        if (bond.who == other)
            mine = &bond;
        if (!weakest || weight(bond) < weight(*weakest) ||
            (weight(bond) == weight(*weakest) && bond.day < weakest->day))
            weakest = &bond;
    }
    if (!mine)
    {
        // Eight at most: a new one gives way to those that weigh more.
        if (weight(*weakest) > std::abs(moved))
            return;
        *weakest = {.who = other, .kind = kind, .day = today};
        mine = weakest;
    }
    s32 most = 100;
    if (kind == TieKind::Friend && moved == 1)
        most = std::max<s32>(mine->value, measures(life).of_evenings);
    mine->value = s8(std::clamp(mine->value + moved, -100, most));
    mine->day = today;
    // What somebody owes or whom he follows is more than a friend; a quarrel ends all of it.
    if (mine->value < 0)
        mine->kind = TieKind::Foe;
    else if (kind != TieKind::Foe && (kind != TieKind::Friend || mine->kind == TieKind::Foe))
        mine->kind = kind;
    else if (mine->kind == TieKind::Foe)
        mine->kind = TieKind::Friend;
}

void remember(Life& life, const Index person, const u32 entry, const Part part_in_it, const u8 weight)
{
    State& s = life.s;
    if (person >= s.people.size() || !s.people[person].alive() || !entry || !weight)
        return;
    Memory* lightest = nullptr;
    for (Memory& memory : s.pasts[person].memories)
    {
        if (memory.entry == entry)
        {
            memory.weight = std::max(memory.weight, weight);
            memory.part = std::min(memory.part, u8(part_in_it));
            return;
        }
        if (!lightest || memory.weight < lightest->weight ||
            (memory.weight == lightest->weight && memory.entry < lightest->entry))
            lightest = &memory;
    }
    if (lightest->entry && lightest->weight > weight)
        return;
    const auto it = std::ranges::lower_bound(s.journal, entry, {}, &Entry::number);
    const bool known = it != s.journal.end() && it->number == entry;
    *lightest = {entry, u8(part_in_it), weight, u16(day_of(known ? it->time : s.now))};
    if (known)
        it->flags = u8(it->flags | EntryFlags::Kept);
}

void dream(Life& life, const Index person, const u8 row)
{
    State& s = life.s;
    if (person >= s.people.size() || !s.people[person].alive() || row >= life.r.dreams.size() ||
        !life.r.dreams[row].weight)
        return;
    Dice dice = life.dice(s.people[person]);
    takes_dream(life, person, s.people[person].company, row, dice);
}

void hear(Life& life, const Index person, const Entry& entry, const Part by)
{
    State& s = life.s;
    if (person >= s.people.size() || !s.people[person].alive())
        return;
    // (The journal may move while he acts on it.)
    const Entry told = entry;
    Person& p = s.people[person];
    Past& past = s.pasts[person];
    // What he heard already and holds in mind moves him no second time.
    if (std::ranges::contains(past.memories, told.number, &Memory::entry))
        return;
    const Spot spot = spot_of(life, p);
    const bool is_who = told.who == p.serial, is_whom = told.whom == p.serial;
    const bool now = since(s.now, told.time) < g_people->fresh;
    const bool there = by == Part::Saw || (by == Part::Heard && now && ((told.place != none && told.place == spot.place) ||
        (told.vertex != none && told.vertex == spot.vertex)));
    const Part role = is_who ? (passive(told.kind) ? Part::Suffered : Part::Did) :
        is_whom ? (passive(told.kind) ? Part::Did : Part::Suffered) : there ? Part::Saw : by;
    const s32 of_who = read::tie(s, person, told.who), of_whom = read::tie(s, person, told.whom);

    const s32 share = role == Part::Saw ? g_people->saw : role > Part::Saw ? g_people->heard : whole;
    const s32 nearness = role > Part::Suffered ? std::max(std::abs(of_who), std::abs(of_whom)) / g_people->tie_part : 0;
    remember(life, person, told.number, role, u8(std::clamp(part(told.weight, share) + nearness, 1, 100)));

    const Community* community = community_of(life, p);
    if (!community || !community->speaks)
        return;
    const Company* company = company_of(life, p);
    const auto in_it = [&](const Serial serial) {
        const Index other = s.person(serial);
        return company && other != none && s.people[other].company == p.company;
    };
    // (Whoever writes an entry may have made the tie already.)
    const auto tied_today = [&](const Serial serial) {
        return std::ranges::any_of(past.ties, [&](const Tie& bond) {
            return bond.who == serial && bond.day == u16(day_of(s.now));
        });
    };
    // Whose hand it was is known to those who were there, and to others when somebody living saw it.
    const Serial hand = told.flags & EntryFlags::Seen || there ? told.whom : nobody;
    switch (told.kind)
    {
    case EntryKind::Killed:
        if (is_who || is_whom)
            break;
        if (of_who >= measures(life).friendship && hand != nobody)
        {
            tie(life, person, hand, TieKind::Foe, -(measures(life).friendship + of_who / g_people->hates_part));
            avenge(life, person, hand, of_who);
        }
        else if (of_who <= -measures(life).friendship && hand != nobody)
            tie(life, person, hand, TieKind::Friend, g_ties->foe_killed);
        lost_object(life, person, told, there);
        break;
    case EntryKind::FoundDead:
    case EntryKind::Lost:
    case EntryKind::Turned:
        if (!is_who)
            lost_object(life, person, told, there || is_whom);
        break;
    case EntryKind::Wounded:
    case EntryKind::Robbed:
        if (is_who)
            tie(life, person, told.whom, TieKind::Foe,
                told.kind == EntryKind::Robbed ? g_ties->robbed : g_ties->wounded);
        else if (!is_whom && of_who >= measures(life).friendship)
            tie(life, person, hand, TieKind::Foe, g_ties->friend_hurt);
        break;
    case EntryKind::Saved:
    case EntryKind::Helped:
        if (is_who)
            more(past.saved);
        else if (is_whom)
        {
            const bool owes = tied_today(told.who) && std::ranges::any_of(past.ties, [&](const Tie& bond) {
                return bond.who == told.who && bond.kind == TieKind::Saviour;
            });
            if (!owes)
                tie(life, person, told.who, TieKind::Saviour, g_ties->saved);
        }
        else if (of_whom >= measures(life).friendship)
            tie(life, person, told.who, TieKind::Friend, g_ties->friend_saved);
        break;
    case EntryKind::Answered:
        if (is_whom && !tied_today(told.who))
            tie(life, person, told.who, TieKind::Friend, g_ties->heard_met);
        break;
    case EntryKind::Cheated:
        if (is_whom && !tied_today(told.who))
            tie(life, person, told.who, TieKind::Foe, g_ties->heard_cheated);
        break;
    case EntryKind::Fought:
        // Those who stood together, each of every other.
        if (company && there && (in_it(told.who) || in_it(told.whom)))
            for (Index i = company->first; i != none; i = s.people[i].next)
                if (i != person)
                    tie(life, person, s.people[i].serial, TieKind::Friend, g_ties->stood_together);
        break;
    default: break;
    }
}

// ---- wounds, death, departure ---------------------------------------------------------------------------------------

void wound(Life& life, const Index person, const Cause cause, const Serial by, const Index place, const Index vertex)
{
    State& s = life.s;
    if (person >= s.people.size() || !s.people[person].alive() || spared(life, person, cause))
        return;
    Person& p = s.people[person];
    Past& past = s.pasts[person];
    const Spot spot = spot_of(life, p);
    const Index where = place != none ? place : spot.place;
    Dice dice = life.dice(p);
    p.health = u8(p.wounded(s.now) ? std::max(p.health - roll(dice, g_people->hurt_again), g_people->hurt_least) :
        std::min<s32>(p.health, roll(dice, g_people->hurt)));
    const bool treated = where < s.places.size() && life.m.places[where].kinds & Kinds::Base &&
        places::friendly(life, p.community, where);
    p.well = s.now + (treated ? life.r.limit.wound_treated : life.r.limit.wound);
    life.at(p.well, EventKind::Wound, p.serial);
    more(past.wounds);
    if (high(past.loads[0]))
        past.loads[0] = packed(low(past.loads[0]), high(past.loads[0]) - 1);
    else
        satisfy(life, p, Need::Supplies, g_people->no_dressing);

    if (!(p.marks & Marks::Online))
        life.intend_person(person, intent::Hurt{p.health});
    journal::write(life, {.kind = EntryKind::Wounded, .cause = cause, .weight = g_weights->wounded,
        .place = where, .vertex = vertex != none ? vertex : spot.vertex, .who = p.serial, .whom = by,
        .about = p.community, .flags = EntryFlags::Community});
    // He lies down where he is; in a fight and on the way there is no time for it.
    if (const Company* company = company_of(life, p); company && company->way == Way::Stays && company->place != none)
        days::settle(life, person);
}

bool die(Life& life, const Index person, const Cause cause, const Serial killer, const Index place, const Index vertex,
    const bool seen, const bool told, const Eyes* const eyes)
{
    State& s = life.s;
    if (person >= s.people.size() || !s.people[person].alive() || (told && spared(life, person, cause)))
        return false;
    const Person was = s.people[person];
    const Past past = s.pasts[person];
    const Spot spot = spot_of(life, was);
    const Index where = place != none ? place : spot.place, at = vertex != none ? vertex : spot.vertex;
    const bool role = has_role(life, was, past);
    const bool by_somebody =
        killer != nobody || cause == Cause::Person || cause == Cause::Beast || cause == Cause::Player;

    // Of a hand nobody saw the body says no more than that it was a man's.
    const bool nameless = eyes && killer == the_player && eyes->deed.empty();

    // Told while he is still one of them, so that it is known who stood beside him.
    const u32 entry = journal::write(life, {.kind = by_somebody ? EntryKind::Killed : EntryKind::Lost,
        .cause = nameless ? Cause::Person : cause,
        .weight = u8(std::min(g_weights->killed + g_weights->killed_for_step * was.step +
            (role && was.freedom != Freedom::Free ? g_weights->killed_with_role : 0), 100)),
        .place = where, .vertex = at, .who = was.serial, .whom = nameless ? nobody : killer,
        .about = was.community, .flags = u8(EntryFlags::Community | (seen ? EntryFlags::Seen : 0)), .eyes = eyes});
    departs(life, person, entry);
    // (The fear a far fight leaves is written by the fight, once for all who fell in it.)
    if (where != none && !(told && by_somebody))
        places::frighten(life, where, g_people->fear);

    const Index by = s.person(killer);
    if (by != none && by != person)
    {
        const u8 theirs = s.people[by].community;
        if (theirs != was.community && theirs < life.communities() && was.community < life.communities())
            factions::tension(life, theirs, was.community, life.r.limit.tension_killed);
        more(s.pasts[by].people);
        if (told)
        {
            const s32 gained = roll(life.dice(s.people[by]), g_people->kill_rank);
            rise(life, by, gained);
        }
    }
    if (told)
    {
        inherit(life, person);
        const u16 hand = killer == the_player ? u16(0) : by != none ? s.people[by].object : u16(0xffff);
        life.intend_person(person, intent::Die{cause, hand, at, where, true});
    }
    release(life, person);
    // A pursuit ends with whom it is after.
    std::erase_if(s.pursuits, [&](const Pursuit& pursuit) { return pursuit.whom == was.serial; });
    if (role)
        places::vacate(life, was.home, was, past);
    return true;
}

void leave(Life& life, const Index person)
{
    State& s = life.s;
    if (person >= s.people.size() || !s.people[person].alive())
        return;
    const Person was = s.people[person];
    const Past past = s.pasts[person];
    const Spot spot = spot_of(life, was);
    const u32 entry = journal::write(life, {.kind = EntryKind::Left,
        .weight = u8(std::min(g_weights->left + g_weights->left_for_step * was.step, 100)),
        .place = spot.place, .vertex = spot.vertex, .who = was.serial, .about = was.community,
        .flags = EntryFlags::Community});
    departs(life, person, entry);
    // The last of a company takes its squad with him.
    if (was.company != none && s.companies[was.company].count < 2)
        life.intend(was.company, intent::Leave{});
    else
        life.intend_person(person, intent::Leave{});
    const bool role = has_role(life, was, past);
    release(life, person);
    std::erase_if(s.pursuits, [&](const Pursuit& pursuit) { return pursuit.whom == was.serial; });
    if (role)
        places::vacate(life, was.home, was, past);
}

void drop(Life& life, const Index person)
{
    State& s = life.s;
    if (person >= s.people.size() || !s.people[person].alive())
        return;
    departs(life, person, 0);
    release(life, person);
}

// ---- another life in the Zone ---------------------------------------------------------------------------------------

bool turn(Life& life, const Index person)
{
    State& s = life.s;
    if (person >= s.people.size() || !s.people[person].alive() || spared(life, person, Cause::Hazard))
        return false;
    const Community* community = community_of(life, s.people[person]);
    const u8 into = community ? community->turns_into : none8;
    if (into >= life.communities() || into == s.people[person].community)
        return false;
    const Person was = s.people[person];
    const Past before = s.pasts[person];
    const bool role = has_role(life, was, before);
    const Spot spot = spot_of(life, s.people[person]);
    journal::write(life, {.kind = EntryKind::Turned, .cause = Cause::Hazard, .weight = g_weights->turned,
        .place = spot.place, .vertex = spot.vertex, .who = s.people[person].serial, .about = into,
        .flags = EntryFlags::Community});
    days::rise(life, person);
    if (const Index company = s.people[person].company; company != none)
        companies::remove(life, company, person);

    // Name, record and ties stay his; wishes, calling and home do not.
    Person& p = s.people[person];
    Past& past = s.pasts[person];
    counted(life, p.community, -1);
    counted(life, into, 1);
    p.community = into;
    p.freedom = Freedom::Free;
    p.calling = none8;
    p.home = none;
    p.marks = Marks::Alive;
    p.health = 100;
    p.well = 0;
    p.generation = u8(p.generation + 1);
    past.evidence = 0;
    past.successor = 0;
    past.dream = none8;
    past.dream_object = 0;
    past.homeward = 0;
    life.intend_person(person, intent::Turn{into});
    if (was.freedom >= Freedom::Tethered)
        homes(life, was.home);
    if (role)
        places::vacate(life, was.home, was, before);
    return true;
}

void join(Life& life, const Index person, const u8 community, const Index company)
{
    State& s = life.s;
    if (!frame::may_join(life, person, community))
        return;
    Index leader = none;
    if (company != none)
    {
        if (company >= s.companies.size() || company == s.people[person].company)
            return;
        const Company& theirs = s.companies[company];
        if (theirs.way == Way::Gone || theirs.community != community || theirs.flags & no_script)
            return;
        // Nobody follows somebody below him.
        leader = companies::leader(s, theirs);
        if (leader != none && s.people[leader].step < s.people[person].step)
            return;
    }
    const Spot spot = spot_of(life, s.people[person]);
    days::rise(life, person);
    if (const Index old = s.people[person].company; old != none)
        companies::remove(life, old, person);

    Person& p = s.people[person];
    Past& past = s.pasts[person];
    const bool another = p.community != community;
    if (another)
    {
        counted(life, p.community, -1);
        counted(life, community, 1);
        p.community = community;
        p.home = none;
        past.evidence = u16(past.evidence & ~Evidence::Placed);
        if (p.calling >= life.r.callings.size() || !life.r.communities[community].callings[p.calling])
        {
            Dice dice = life.dice(p);
            p.calling = drawn_calling(life, dice, community, p.step);
        }
    }
    if (company != none)
    {
        companies::add(life, company, person);
        p.home = s.companies[company].home;
    }
    p.freedom = freedom(past.evidence, household(life, p));
    p.generation = u8(p.generation + 1);

    const Serial whom = leader == none ? nobody : s.people[leader].serial;
    journal::write(life, {.kind = EntryKind::Joined,
        .weight = another ? g_weights->joined_faction : g_weights->joined_company, .place = spot.place,
        .vertex = spot.vertex, .who = p.serial, .whom = whom, .about = community,
        .flags = EntryFlags::Community | EntryFlags::Seen});
    tie(life, person, whom, TieKind::Leader, g_ties->leads);
    life.intend_person(person, intent::Join{community, company == none ? u16(0xffff) : s.companies[company].object});
    if (const Dream* row = dream_of(life, person);
        row && row->aim == Dream::Aim::Faction && came_true(life, person, *row))
        fulfil(life, person, *row);
    if (company != none && s.companies[company].way == Way::Stays && s.companies[company].place != none)
        days::settle(life, person);
}

void rise(Life& life, const Index person, const s32 rank)
{
    State& s = life.s;
    if (person >= s.people.size() || !s.people[person].alive() || !rank)
        return;
    Person& p = s.people[person];
    Past& past = s.pasts[person];
    const Community* community = community_of(life, p);
    const bool online = p.marks & Marks::Online;
    const u8 was = p.step;

    // One step at a time, far away one in ten days, and none where the rank is a part of the name.
    const bool bound = (community && community->titled) ||
        (!online && past.climbed && since(s.now, past.climbed_at) < life.r.limit.rank_class);
    const u32 above = u32(was) + (bound ? 1 : 2);
    s32 grown = std::clamp(p.rank + rank, 0, 0xffff);
    if (above < life.r.steps.size())
        grown = std::min<s32>(grown, std::max<s32>(life.r.steps[above].from - 1, p.rank));
    if (grown == p.rank)
        return;
    const intent::Rise rises{grown - p.rank};
    p.rank = u16(grown);
    p.step = life.r.step_of(p.rank);
    if (p.step <= was)
    {
        life.intend_person(person, rises);
        if (p.step != was && p.company != none)
            frame::restep(life, p.company);
        return;
    }

    if (!online)
    {
        past.climbed = u8(std::min(past.climbed + 1, 0xff));
        past.climbed_at = s.now;
    }
    if (p.calling < life.r.callings.size() && life.r.callings[p.calling].most_step < p.step &&
        p.freedom < Freedom::Tethered)
    {
        Dice dice = life.dice(p);
        p.calling = drawn_calling(life, dice, p.community, p.step);
    }
    if (p.company != none)
        frame::restep(life, p.company);
    life.intend_person(person, rises);
    // What he wears is changed where the player does not see it.
    if (!online)
        life.intend_person(person, intent::Rise{.kit = true});
    const Spot spot = spot_of(life, p);
    journal::write(life, {.kind = EntryKind::Rose,
        .weight = u8(std::min(g_weights->rose + g_weights->rose_for_step * p.step, 100)), .place = spot.place,
        .vertex = spot.vertex, .who = p.serial, .about = p.community,
        .flags = EntryFlags::Community | EntryFlags::Seen, .amount = p.rank});
}

void earn(Life& life, const Index person, const s32 money)
{
    State& s = life.s;
    if (person >= s.people.size() || !s.people[person].alive())
        return;
    Person& p = s.people[person];
    const s64 before = p.purse, purse = std::clamp<s64>(before + money, 0, most_money);
    if (purse == before)
        return;
    p.purse = u32(purse);
    life.intend_person(person, intent::Purse{s32(std::max<s64>(purse - before, -most_money))});
    if (const Dream* row = money > 0 ? dream_of(life, person) : nullptr; row &&
        (row->aim == Dream::Aim::Savings || row->aim == Dream::Aim::Kit || row->aim == Dream::Aim::Debt) &&
        came_true(life, person, *row))
        fulfil(life, person, *row);
}

// ---- the dream ------------------------------------------------------------------------------------------------------

void dream(Life& life, const Index person)
{
    State& s = life.s;
    if (person >= s.people.size() || !s.people[person].alive())
        return;
    Person& p = s.people[person];
    Past& past = s.pasts[person];
    if (!dreams(life, p))
    {
        past.dream = none8;
        past.dream_object = 0;
        past.homeward = 0;
        return;
    }
    if (past.homeward)
        return;
    const Dream* row = dream_of(life, person);
    if (!row)
    {
        begin_dream(life, person, p.company);
        return;
    }
    if (came_true(life, person, *row))
    {
        fulfil(life, person, *row);
        return;
    }

    // Its object is lost when nobody is left of the faction, or nobody speaks of him any more.
    const u32 object = past.dream_object;
    bool lost = false;
    if (row->aim == Dream::Aim::Faction)
        lost = object >= s.populations.size() || !s.populations[object].alive;
    else if (row->aim == Dream::Aim::Person)
        lost = object != the_player && s.person(object) == none && !s.gone(object);
    if (lost)
    {
        begin_dream(life, person, p.company);
        return;
    }
    if (day_of(s.now) >= past.dream_day + measures(life).dream_days)
    {
        // Once in a while somebody wants something else, the less constant the sooner.
        const s32 constancy = trait(p, Trait::Diligence) + trait(p, Trait::Loyalty);
        past.dream_day = u16(day_of(s.now));
        if (life.dice(p).chance(std::clamp(g_people->dream_changes - constancy,
                g_people->dream_within.x, g_people->dream_within.y)))
        {
            begin_dream(life, person, p.company);
            return;
        }
    }
    if (row->aim == Dream::Aim::Faction && frame::may_join(life, person, u8(object)))
        join(life, person, u8(object), would_take(life, person, u8(object)));
}

bool homeward(const Life& life, const Index person)
{
    const State& s = life.s;
    if (person >= s.people.size() || !s.people[person].alive() || !dreams(life, s.people[person]))
        return false;
    const Past& past = s.pasts[person];
    // Worn out: wounded again and again, or for a year and more than once.
    return past.homeward || past.wounds >= g_people->wounds_most ||
        (past.wounds >= g_people->wounds_tired && since(s.now, past.entered) >= g_people->tired_after);
}
} // namespace life::people
