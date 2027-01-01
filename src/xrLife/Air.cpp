// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What people write to each other over their PDAs (docs/dead-air/STORIES.md). Whoever writes lives, has a radio, is
// awake and knows what he speaks of; whoever reads it may act on it, and a call is answered by a company that really
// sets out.

#include "stdafx.h"
#include "Systems.h"

#include <bit>

namespace life::air
{
namespace
{
constexpr u32 of_air = 0x200; // questions of Life::dice(what, who), apart from the kinds of events

// configs\engine\life_talks.ltx
struct Talks
{
    u32 castings, role_weight, role_knows_player, role_on_his_level, role_tie_part, uncaused_tried, matters_tried,
        matter_base, few, kept, asked, given_most, worth_selling, comrades, dressed_to, wound_part, death_heard,
        slow_part, reaches, taken_waits, looks;
    s32 tie_back_part, with_new_words, with_old_words, matter_weight, matter_by_weight, needs_first, rounded_to, cheats_from,
        cheats_by, cheats_most, matter_spread, story_spread, fewest_left;
    s64 pay_most;
    Ivector2 first, again, first_matter, first_story, answer_first, look_again;
    Time asleep, news_waits, mourned, urgent_within;

    void Read(const Tuning::Section& in)
    {
        in(castings, "castings", 1);
        in(role_weight, "role_weight", 1);
        in(role_knows_player, "role_knows_player");
        in(role_on_his_level, "role_on_his_level");
        in(role_tie_part, "role_tie_part", 1);
        in(uncaused_tried, "uncaused_tried");
        in(matters_tried, "matters_tried");
        in(tie_back_part, "tie_back_part", 1);
        in(with_new_words, "with_new_words", 0);
        in(with_old_words, "with_old_words", 0);
        in(matter_base, "matter_base", 1);
        in(matter_weight, "matter_weight", 0);
        in(matter_by_weight, "matter_by_weight", 0);
        in(needs_first, "needs_first", 0, 1000);
        in(few, "few");
        in(kept, "kept");
        in(asked, "asked", 0, 65535);
        in(given_most, "given_most");
        in(worth_selling, "worth_selling");
        in(rounded_to, "rounded_to", 1);
        in(pay_most, "pay_most", 0);
        in(comrades, "comrades");
        in(cheats_from, "cheats_from");
        in(cheats_by, "cheats_by", 0);
        in(cheats_most, "cheats_most", 0, 1000);
        in(dressed_to, "dressed_to", 0, 100);
        in(wound_part, "wound_part", 1);
        in(death_heard, "death_heard", 0, 100);
        read_time(in, first, "first", minute);
        read_time(in, again, "again", minute);
        read_time(in, first_matter, "first_matter", minute);
        read_time(in, first_story, "first_story", hour);
        in(matter_spread, "matter_spread", 0, 999);
        in(story_spread, "story_spread", 0, 999);
        in(fewest_left, "fewest_left", 1, 1000);
        in(slow_part, "slow_part", 1);
        read_time(in, answer_first, "answer_first", minute);
        in(reaches, "reaches", 0, 100);
        in(taken_waits, "taken_waits", 0, 100);
        read_time(in, asleep, "asleep", hour);
        in(looks, "looks", 1);
        read_time(in, look_again, "look_again", minute);
        read_time(in, news_waits, "news_waits", hour);
        read_time(in, mourned, "mourned", day);
        read_time(in, urgent_within, "urgent_within", hour);
    }
};
const Tuning::Table<Talks> g_talks{"engine_life_talks"};

struct Answers
{
    Ivector2 factor;
    s32 hour_tires, safe, danger_counts, danger_by_courage, tired_from, tired, hungry_from, hungry, wounded,
        no_rounds, too_few, danger_courage, danger_least, danger_hours, sale_worth, pay_most, pay_by_greed,
        pay_least, by_tie, kind, kind_by_company, kind_by_loyalty, kind_by_greed, kind_most, duty, duty_by_loyalty,
        duty_least, strongest, chance_most;
    u32 fit_enough;
    std::array<s32, Limits::steps> by_step;
    s64 hour_costs, pay_base;

    void Read(const Tuning::Section& in)
    {
        in(factor, "factor", 0, 1000000);
        in(hour_tires, "hour_tires", 0);
        in(safe, "safe");
        in(danger_counts, "danger_counts");
        in(danger_by_courage, "danger_by_courage");
        in(tired_from, "tired_from");
        in(tired, "tired", 0);
        in(hungry_from, "hungry_from");
        in(hungry, "hungry", 0);
        in(wounded, "wounded", 0);
        in(no_rounds, "no_rounds", 0);
        in(fit_enough, "fit_enough");
        in(too_few, "too_few", 0);
        in(by_step, "by_step", 0, 1000000);
        in(danger_courage, "danger_courage");
        in(danger_least, "danger_least", 0);
        in(hour_costs, "hour_costs", 1);
        in(danger_hours, "danger_hours", 0);
        in(sale_worth, "sale_worth", 0);
        in(pay_most, "pay_most", 0);
        in(pay_by_greed, "pay_by_greed");
        in(pay_least, "pay_least", 0);
        in(pay_base, "pay_base", 0);
        in(by_tie, "by_tie", 0);
        in(kind, "kind");
        in(kind_by_company, "kind_by_company");
        in(kind_by_loyalty, "kind_by_loyalty");
        in(kind_by_greed, "kind_by_greed");
        in(kind_most, "kind_most", 0);
        in(duty, "duty");
        in(duty_by_loyalty, "duty_by_loyalty");
        in(duty_least, "duty_least", 0);
        in(strongest, "strongest", 0);
        in(chance_most, "chance_most", 0, 1000);
    }
};
const Tuning::Table<Answers> g_answers{"engine_life_answers"};

struct Stirs
{
    s32 by_tie, avoids_by_courage, home_by_courage, joins_by_company, joins_over, pursues_by_loyalty,
        waylays_by_character, goes_by_trait, least, chance_most;

    void Read(const Tuning::Section& in)
    {
        in(by_tie, "by_tie");
        in(avoids_by_courage, "avoids_by_courage");
        in(home_by_courage, "home_by_courage");
        in(joins_by_company, "joins_by_company");
        in(joins_over, "joins_over");
        in(pursues_by_loyalty, "pursues_by_loyalty");
        in(waylays_by_character, "waylays_by_character");
        in(goes_by_trait, "goes_by_trait");
        in(least, "least", 0);
        in(chance_most, "chance_most", 0, 1000);
    }
};
const Tuning::Table<Stirs> g_stirs{"engine_life_stirs"};

[[nodiscard]] const AirMeasures& measures(const Life& life) { return life.r.measures.air; }

constexpr bool in(const u64 mask, const u32 bit) { return bit < 64 && (mask >> bit & 1); }

bool of_people(const Company& c) { return c.way != Way::Gone && c.family == none8; }

Index company_of(const State& s, const Serial serial)
{
    const Index i = s.person(serial);
    return i == none ? none : s.people[i].company;
}

// Where somebody is; none on the way.
Index place_of(const State& s, const Serial serial)
{
    if (serial == the_player)
        return s.player.place;
    const Index company = company_of(s, serial);
    return company < s.companies.size() ? s.companies[company].place : none;
}

// Where he is, in a place or on the way.
std::pair<Index, Index> where_is(const State& s, const Serial serial)
{
    if (serial == the_player)
        return {s.player.place, s.player.vertex};
    const Index company = company_of(s, serial);
    if (company >= s.companies.size())
        return {none, none};
    return {s.companies[company].place, s.companies[company].vertex};
}

Index level_of(const Life& life, const Company& c)
{
    return c.vertex < life.m.vertices.size() ? life.m.vertices[c.vertex].level : none;
}

template <typename Function>
void each_member(const State& s, const Company& c, const Function& run)
{
    for (Index i = c.first; i < s.people.size(); i = s.people[i].next)
        run(i);
}

Talk* keyed(State& s, const u32 key)
{
    const auto it = std::ranges::find(s.talks, key, &Talk::key);
    return it == s.talks.end() ? nullptr : &*it;
}

// ---- terms ----------------------------------------------------------------------------------------------------------

constexpr bool of_two(const Ask what)
{
    return what == Ask::Together || what == Ask::Tie || what == Ask::TieKind || what == Ask::SameCommunity ||
        what == Ask::More || what == Ask::Distance;
}
constexpr bool of_nobody(const Ask what) { return what >= Ask::Motive; }
const Tie* tie_between(const State& s, const Index person, const Serial other)
{
    for (const Tie& bond : s.pasts[person].ties)
        if (bond.who == other && other != nobody)
            return &bond;
    return nullptr;
}

Serial doer_of(const Entry& entry) { return people::passive(entry.kind) ? entry.whom : entry.who; }
Serial victim_of(const Entry& entry) { return people::passive(entry.kind) ? entry.who : entry.whom; }

u32 part_in(const State& s, const Index person, const u32 number)
{
    const Entry* const entry = s.entry(number);
    if (!entry)
        return 64;
    if (doer_of(*entry) == s.people[person].serial)
        return u32(Part::Did);
    if (victim_of(*entry) == s.people[person].serial)
        return u32(Part::Suffered);
    for (const Memory& memory : s.pasts[person].memories)
        if (memory.entry == number)
            return memory.part;
    return 64;
}

// Who fights against a company: a family of beasts or a community, and how many of them there are.
struct Foes
{
    u32 about = none8, count = 0;
    bool beasts = false;
};
Foes foes_of(const State& s, const Index company)
{
    Foes foes;
    for (const Fight& fight : s.fights)
        for (u32 side = 0; side < 2; ++side)
        {
            if (!std::ranges::contains(fight.sides[side], company))
                continue;
            for (const Index i : fight.sides[1 - side])
            {
                if (i >= s.companies.size() || !s.companies[i].count)
                    continue;
                const Company& c = s.companies[i];
                if (!foes.count)
                    foes.beasts = c.family != none8, foes.about = foes.beasts ? c.family : c.community;
                foes.count += c.count;
            }
        }
    return foes;
}

bool true_now(const Life& life, const Talk& talk, const Term& t)
{
    const State& s = life.s;
    const auto among = [&](const s64 value) { return value >= t.least && value <= t.most; };
    switch (t.what)
    {
    case Ask::Motive: return in(t.mask, u32(talk.motive));
    case Ask::Hour:
    {
        const s32 now = s32(hour_of(s.now));
        return t.least <= t.most ? now >= t.least && now < t.most : now >= t.least || now < t.most;
    }
    case Ask::AfterEmission:
        for (size_t i = 0; i < s.hazards.size() && i < life.r.hazards.size(); ++i)
            if (life.r.hazards[i].emission && s.hazards[i].last && among(since(s.now, s.hazards[i].last)))
                return true;
        return false;
    case Ask::Age: return among(read::age(s, life.r, none) / whole);
    case Ask::Amount:
    {
        const Entry* const entry = s.entry(talk.entry);
        return among(entry ? entry->amount : talk.amount);
    }
    case Ask::Ago:
    {
        const Entry* const entry = s.entry(talk.entry);
        return among(since(s.now, entry ? entry->time : talk.began));
    }
    case Ask::Foes: return among(foes_of(s, company_of(s, talk.cast[0])).count);
    case Ask::By:
    {
        if (talk.call == CallKind::Attacked)
            return in(t.mask, u32(talk.is & EntryFlags::Beasts ? Cause::Beast : Cause::Person));
        if (const Entry* const entry = s.entry(talk.entry))
            return in(t.mask, u32(entry->cause));
        // What the scripts tell of: the family of a beast or the community of a man.
        return (talk.is & EntryFlags::Beasts && in(t.mask, u32(Cause::Beast))) ||
            (talk.is & EntryFlags::Community && in(t.mask, u32(Cause::Person)));
    }
    case Ask::Chance:
    {
        Dice dice{s.seed ^ 0x616972ull, talk.key, u32(&t - life.r.terms.data())};
        return dice.chance(t.least);
    }
    default: return false;
    }
}

bool true_of(const Life& life, const Talk& talk, const Term& t, const Index i)
{
    const State& s = life.s;
    const Person& p = s.people[i];
    const Past& past = s.pasts[i];
    const Company* const company = p.company < s.companies.size() ? &s.companies[p.company] : nullptr;
    const Serial other = talk.cast[t.b];
    const auto among = [&](const s64 value) { return value >= t.least && value <= t.most; };
    switch (t.what)
    {
    case Ask::Together:
    {
        const Index here = place_of(s, p.serial);
        return here != none && here == place_of(s, other);
    }
    case Ask::AtHome: return company && company->place != none && company->place == p.home;
    case Ask::Travels: return company && company->way == Way::Walks;
    case Ask::Tie: return among(read::tie(s, i, other));
    case Ask::TieKind:
    {
        const Tie* const bond = tie_between(s, i, other);
        return bond && in(t.mask, u32(bond->kind));
    }
    case Ask::Trait: return t.row < Limits::traits && among(people::trait(p, Trait(t.row)));
    case Ask::Purse: return among(p.purse);
    case Ask::Need: return t.row < Limits::needs && among(people::need(life, p, Need(t.row), s.now));
    case Ask::Step: return among(p.step);
    case Ask::Calling: return in(t.mask, p.calling);
    case Ask::Community: return in(t.mask, p.community);
    case Ask::SameCommunity:
    {
        const Index with = s.person(other);
        const u8 theirs = other == the_player ? s.player.community : with == none ? none8 : s.people[with].community;
        return p.community == theirs;
    }
    case Ask::Dream: return in(t.mask, past.dream);
    case Ask::Leads: return p.marks & Marks::Leads;
    case Ask::Wounded: return p.wounded(s.now);
    case Ask::DaysInZone: return among(since(s.now, past.entered) / day);
    case Ask::People: return among(company ? company->count : 1);
    case Ask::Counted: return among(read::tally(past, Tally(t.row)));
    case Ask::More:
    {
        const Index with = s.person(other);
        return with != none && read::tally(past, Tally(t.row)) - talk.marks[t.a] >
            read::tally(s.pasts[with], Tally(t.row)) - talk.marks[t.b];
    }
    case Ask::Carries: return among(carried(past, Load(t.row)));
    case Ask::Kind:
    {
        const Index here = place_of(s, p.serial);
        return here < life.m.places.size() && (life.m.places[here].kinds & t.mask);
    }
    case Ask::Distance:
    {
        // (Who is on his way is nearest to where he goes.)
        const auto about = [&](const Serial who) {
            const Index at = place_of(s, who), walks = company_of(s, who);
            return at == none && walks < s.companies.size() ? s.companies[walks].goal : at;
        };
        const Index from = about(p.serial), to = about(other);
        if (from == none || to == none)
            return false;
        const u32 way = from == to ? 0 : life.m.metres(from, to);
        return way != ~0u && among(read::travel(way, life.r.limit.pace));
    }
    case Ask::After:
        // What he did or what was done to him; of a death, that of somebody he liked.
        return std::ranges::any_of(past.memories, [&](const Memory& memory) {
            const Entry* const entry = memory.entry ? s.entry(memory.entry) : nullptr;
            if (!entry || u8(entry->kind) != t.row || !among(since(s.now, entry->time)))
                return false;
            const bool death = entry->kind == EntryKind::Killed || entry->kind == EntryKind::Lost ||
                entry->kind == EntryKind::FoundDead;
            return death ? memory.part != u8(Part::Did) && read::tie(s, i, victim_of(*entry)) >= measures(life).liking :
                           memory.part <= u8(Part::Suffered);
        });
    case Ask::Part: return in(t.mask, part_in(s, i, talk.entry));
    case Ask::War:
        return p.community < s.campaigns.size() && s.campaigns[p.community].stage != WarStage::None &&
            s.campaigns[p.community].stage != WarStage::Rest;
    case Ask::KnowsPlayer:
    {
        const Tie* const bond = tie_between(s, i, the_player);
        return bond && among(bond->value) && (!t.mask || in(t.mask, u32(bond->kind)));
    }
    case Ask::PlayerNear: return company && s.player.level != none && level_of(life, *company) == s.player.level;
    default: return false;
    }
}

bool holds(const Life& life, const Talk& talk, const Term& t)
{
    const State& s = life.s;
    if (of_nobody(t.what))
        return true_now(life, talk, t) != t.no;
    const Serial who = talk.cast[t.a];
    if (who == nobody)
        return false;
    const Index i = s.person(who);
    switch (t.what)
    {
    case Ask::Player: return (who == the_player) != t.no;
    case Ask::Hunted:
        return std::ranges::any_of(s.pursuits,
                   [&](const Pursuit& pursuit) { return pursuit.whom == who && pursuit.until > s.now; }) != t.no;
    case Ask::Dead: return (who != the_player && i == none) != t.no;
    default:
        return i != none && (!of_two(t.what) || talk.cast[t.b] != nobody) && true_of(life, talk, t, i) != t.no;
    }
}

std::span<const Term> terms_of(const Life& life, const u16 first, const u8 count)
{
    return {life.r.terms.data() + first, count};
}

// What is asked of nobody, before anybody is looked for.
bool time_for(const Life& life, const Talk& talk, const std::span<const Term> terms)
{
    return std::ranges::all_of(terms, [&](const Term& t) { return !of_nobody(t.what) || holds(life, talk, t); });
}

bool all_hold(const Life& life, const Talk& talk, const std::span<const Term> terms)
{
    return std::ranges::all_of(terms, [&](const Term& t) { return holds(life, talk, t); });
}

// What is asked once `role` is cast. What two have to be to each other waits until both of them are there: whom the
// matter names is known from the beginning, a friend of his may be looked for days later.
bool fits(const Life& life, const Talk& talk, const std::span<const Term> terms, const u32 role)
{
    return std::ranges::all_of(terms, [&](const Term& t) {
        if (of_nobody(t.what) || (t.a != role && !(of_two(t.what) && t.b == role)))
            return true;
        return (of_two(t.what) && talk.cast[t.a == role ? t.b : t.a] == nobody) || holds(life, talk, t);
    });
}

// ---- who writes and who reads ---------------------------------------------------------------------------------------

bool asleep(const Life& life, const Person& p)
{
    const State& s = life.s;
    if (p.company < s.companies.size() && s.companies[p.company].way != Way::Stays)
        return false;
    return p.activity < life.r.activities.size() && life.r.activities[p.activity].show == Show::Sleeps;
}

// `pressing`: a matter for which one wakes up and writes under fire.
bool can_write(const Life& life, const Index i, const bool pressing)
{
    const State& s = life.s;
    const Person& p = s.people[i];
    if (!p.alive() || !(p.marks & Marks::Radio) || p.community >= life.communities())
        return false;
    const Community& community = life.r.communities[p.community];
    if (!community.speaks && !(pressing && community.cries))
        return false;
    if (p.company < s.companies.size() && s.companies[p.company].flags & Flags::Captive)
        return false; // what he had is theirs now
    if (pressing)
        return true;
    if (asleep(life, p))
        return false;
    if (p.company >= s.companies.size())
        return true;
    const Company& c = s.companies[p.company];
    const Index level = level_of(life, c);
    return c.way != Way::Fights && !(c.flags & Flags::Hides) && (level == none || !hazards::raging(life, level));
}

bool wrote_lately(const Life& life, const Serial who)
{
    const State& s = life.s;
    for (auto it = s.said.rbegin(); it != s.said.rend() && since(s.now, it->time) < life.r.limit.air_person; ++it)
        if (it->who == who)
            return true;
    return false;
}

u8 channel_of(const Life& life, const Story& story, const u8 community)
{
    return story.faction || !life.r.communities[community].open ? community : none8;
}

bool hears(const Life& life, const u8 channel, const u8 community)
{
    return community < life.communities() &&
        (channel == none8 ? life.r.communities[community].speaks : channel == community);
}

// One of `people` for a role, whoever the player knows or may meet a little more likely. He is entered into the talk.
Index choose(const Life& life, Talk& talk, const std::span<const Index> people, const std::span<const Term> terms,
    const std::span<const Term> more, const u32 role, Dice& dice)
{
    const State& s = life.s;
    Index chosen = none;
    u32 total = 0;
    for (const Index i : people)
    {
        const Serial serial = s.people[i].serial;
        talk.cast[role] = nobody;
        if (std::ranges::find(talk.cast, serial) != std::end(talk.cast))
            continue;
        talk.cast[role] = serial;
        if (!fits(life, talk, terms, role) || !all_hold(life, talk, more))
            continue;
        u32 weight = g_talks->role_weight;
        if (tie_between(s, i, the_player))
            weight += g_talks->role_knows_player;
        if (const Index c = s.people[i].company;
            c < s.companies.size() && level_of(life, s.companies[c]) == s.player.level)
            weight += g_talks->role_on_his_level;
        if (role)
            weight += u32(std::abs(read::tie(s, i, talk.cast[0]))) / g_talks->role_tie_part;
        total += weight;
        if (dice.below(total) < weight)
            chosen = i;
    }
    talk.cast[role] = chosen == none ? nobody : s.people[chosen].serial;
    return chosen;
}

xr_vector<Index> living(const State& s)
{
    xr_vector<Index> all;
    for (size_t i = 0; i < s.people.size(); ++i)
        if (s.people[i].alive())
            all.push_back(Index(i));
    return all;
}

xr_vector<Index> writers(const Life& life, const bool pressing)
{
    const State& s = life.s;
    xr_vector<Serial> tired;
    if (!pressing)
        for (auto it = s.said.rbegin(); it != s.said.rend() && since(s.now, it->time) < life.r.limit.air_person; ++it)
            tired.push_back(it->who);
    std::ranges::sort(tired);
    xr_vector<Index> all;
    for (size_t i = 0; i < s.people.size(); ++i)
        if (can_write(life, Index(i), pressing) && !std::ranges::binary_search(tired, s.people[i].serial))
            all.push_back(Index(i));
    return all;
}

// ---- calls ----------------------------------------------------------------------------------------------------------

Load load_of(const u32 good)
{
    return good == Goods::Meals ? Load::Meals : good == Goods::Dressings ? Load::Dressings :
        good == Goods::Rounds ? Load::Rounds : Load::Valuables;
}

// What the counts of a load are taken by: rounds by the magazine, everything else by the piece.
u32 piece_of(const u32 good) { return good == Goods::Rounds ? g_loads->rounds / g_loads->magazines : 1; }

u32 pieces(const Past& past, const u32 good) { return carried(past, load_of(good)) / piece_of(good); }

// What he can do without: all of the artefacts, of the rest what is over his own needs.
u32 for_sale(const Past& past, const u32 good)
{
    const u32 has = carried(past, load_of(good)), own = good == Goods::Artefacts ? 0 : g_talks->kept * piece_of(good);
    return has > own ? has - own : 0;
}

s32 worth_of(const Life& life, const u32 good, const u32 loads)
{
    if (good == Goods::Artefacts)
        return s32(loads * money_of_valuable);
    return good < life.r.goods.size() ?
        s32(s64(life.r.goods[good].price) * loads / (good == Goods::Rounds ? g_loads->rounds : 1)) : 0;
}

s32 rounded(const s32 money) { return money / g_talks->rounded_to * g_talks->rounded_to; }

// The nearest lair where beasts are now.
Index lair_near(const Life& life, const Index place, const u32 within)
{
    Index best = none;
    u32 nearest = within + 1;
    for (size_t i = 0; i < life.m.places.size(); ++i)
    {
        if (!(life.m.places[i].kinds & Kinds::Lair) || !life.s.places[i].beasts || i == place)
            continue;
        if (const u32 way = life.m.metres(place, Index(i)); way < nearest)
            nearest = way, best = Index(i);
    }
    return best;
}

u32 family_at(const Life& life, const Index place)
{
    u32 family = none8;
    places::each_at(life.s, life.m, place, [&](Index, const Company& c) {
        if (c.family != none8 && family == none8)
            family = c.family;
    });
    return family;
}

// What a call of this kind is about, and whether he has a reason for it at all.
bool has_reason(const Life& life, const Story& story, Talk& talk)
{
    const State& s = life.s;
    const Index caller = s.person(talk.cast[0]);
    if (caller == none || s.people[caller].company >= s.companies.size())
        return false;
    const Person& p = s.people[caller];
    const Past& past = s.pasts[caller];
    const Company& c = s.companies[p.company];
    talk.call = story.call;
    talk.is = 0;
    if (c.place == none || c.flags & (Flags::Led | Flags::Hides) ||
        (c.way != Way::Stays && story.call != CallKind::Attacked))
        return false;
    talk.place = c.place;
    talk.amount = s32(std::min<s64>(rounded(part(p.purse, story.pay)), g_talks->pay_most));
    switch (story.call)
    {
    case CallKind::Wounded:
    {
        // As long as somebody of them can dress it, it is no matter for strangers.
        bool hurt = false, dressed = false;
        each_member(s, c, [&](const Index i) {
            const bool wounded = s.people[i].wounded(s.now);
            hurt |= wounded;
            dressed |= !wounded && carried(s.pasts[i], Load::Dressings);
        });
        talk.about = Goods::Dressings;
        talk.is = EntryFlags::Good;
        return hurt && !dressed;
    }
    case CallKind::Goods:
    {
        u32 least = g_talks->few;
        talk.is = EntryFlags::Good;
        for (const u8 good : {u8(Goods::Dressings), u8(Goods::Meals), u8(Goods::Rounds)})
        {
            if (story.good != none8 && story.good != good)
                continue;
            if (const u32 count = pieces(past, good); count < least)
                least = count, talk.about = good;
        }
        return least < g_talks->few && !(life.m.places[c.place].kinds & Kinds::Base);
    }
    case CallKind::Sale:
    {
        talk.about = story.good == none8 ? u32(Goods::Artefacts) : story.good;
        talk.is = EntryFlags::Good;
        const u32 loads = for_sale(past, talk.about);
        talk.amount = rounded(part(worth_of(life, talk.about, loads), measures(life).price_by_word));
        return talk.amount &&
            loads >= (talk.about == Goods::Artefacts ? g_talks->worth_selling : g_talks->few * piece_of(talk.about));
    }
    case CallKind::Nest:
    {
        const Index lair = lair_near(life, c.place, measures(life).near_lair);
        if (lair == none)
            return false;
        talk.place = lair;
        talk.about = family_at(life, lair);
        talk.is = EntryFlags::Beasts;
        return talk.about != none8;
    }
    case CallKind::Missing:
    {
        const Entry* const entry = s.entry(talk.entry);
        if (!entry || entry->place == none)
            return false;
        talk.place = entry->place;
        talk.about = entry->about;
        talk.is = EntryFlags::Company;
        return s.company_keyed(entry->about) != none;
    }
    case CallKind::Escort:
        return c.home < life.m.places.size() && c.home != c.place && !(c.flags & (Flags::Held | Flags::Online));
    case CallKind::Comrades:
        return c.count <= g_talks->comrades &&
            !(c.flags & (Flags::Held | Flags::Asked | Flags::Protected | Flags::Resident));
    case CallKind::Attacked:
    {
        const Foes foes = foes_of(s, p.company);
        talk.about = foes.about;
        talk.is = foes.beasts ? EntryFlags::Beasts : EntryFlags::Community;
        return c.way == Way::Fights && foes.count;
    }
    case CallKind::Visit: return life.m.places[c.place].kinds & (Kinds::Camp | Kinds::Base);
    default: return false;
    }
}

// The call a need is met like; of the others only word goes round.
constexpr CallKind call_of(const OfferKind kind)
{
    switch (kind)
    {
    case OfferKind::Goods: return CallKind::Goods;
    case OfferKind::Nest: return CallKind::Nest;
    case OfferKind::Missing: return CallKind::Missing;
    case OfferKind::Escort: return CallKind::Escort;
    default: return CallKind::None;
    }
}

// Somebody who promises pay and does not mean it.
bool will_cheat(const Life& life, const Talk& talk)
{
    const Index caller = life.s.person(talk.cast[0]);
    if (caller == none || !talk.amount || talk.need || talk.call == CallKind::Sale)
        return false;
    const Person& p = life.s.people[caller];
    Dice dice{life.s.seed ^ 0x6368656174ull, talk.key, p.serial};
    const s32 character = people::trait(p, Trait::Greed) - people::trait(p, Trait::Loyalty) - g_talks->cheats_from;
    return dice.chance(std::clamp(character * g_talks->cheats_by, 0, g_talks->cheats_most));
}

// A call of his own, not one for his base.
bool own_call(const Talk& talk) { return talk.call != CallKind::None && (!talk.need || talk.flags & TalkFlags::Own); }

// Only where an open call has its caller somebody still waits. (Who called may have died or gone over to others.)
void release(State& s)
{
    for (size_t i = 0; i < s.companies.size(); ++i)
        if (s.companies[i].flags & Flags::Awaits && std::ranges::none_of(s.talks, [&](const Talk& talk) {
                return own_call(talk) && !(talk.flags & (TalkFlags::Done | TalkFlags::Together)) &&
                    company_of(s, talk.cast[0]) == i;
            }))
            s.companies[i].flags &= u16(~Flags::Awaits);
}

// What somebody asks for himself and the player may take upon him is a task like those of the bases.
void make_offer(Life& life, Talk& talk)
{
    State& s = life.s;
    const Index caller = company_of(s, talk.cast[0]);
    Offer offer{
        .giver = talk.cast[0], .place = talk.place, .about = talk.about, .pay = talk.amount, .until = talk.until};
    switch (talk.call)
    {
    case CallKind::Goods:
        offer.kind = OfferKind::Goods;
        offer.good = u8(talk.about);
        offer.amount = u16(g_talks->asked);
        break;
    case CallKind::Nest:
        if (talk.place >= s.places.size())
            return;
        offer.kind = OfferKind::Nest;
        offer.amount = s.places[talk.place].beasts;
        break;
    case CallKind::Missing:
    {
        const Index lost = s.company_keyed(talk.about);
        if (lost == none)
            return;
        offer.kind = OfferKind::Missing;
        offer.amount = s.companies[lost].count;
        break;
    }
    case CallKind::Escort:
        if (caller >= s.companies.size())
            return;
        offer.kind = OfferKind::Escort;
        offer.amount = s.companies[caller].count;
        offer.about = s.companies[caller].key;
        break;
    default: return;
    }
    offer.key = s.next_offer++;
    talk.need = offer.key;
    talk.flags |= TalkFlags::Own;
    s.offers.push_back(offer);
    life.intend(intent::OfferMade{offer.key});
}

void end_offer(Life& life, Talk& talk)
{
    if (!(talk.flags & TalkFlags::Own))
        return;
    const auto offer = std::ranges::find(life.s.offers, talk.need, &Offer::key);
    if (offer == life.s.offers.end() || offer->over)
        return;
    if (offer->taken)
        journal::let_go(life, *offer);
    offer->over = true;
    offer->until = life.s.now + measures(life).remembered_offer;
    life.intend(intent::OfferOver{offer->key});
}

void finish(Life& life, const u32 key)
{
    State& s = life.s;
    const auto it = std::ranges::find(s.talks, key, &Talk::key);
    if (it == s.talks.end())
        return;
    end_offer(life, *it);
    const bool called = it->call != CallKind::None;
    s.talks.erase(it);
    if (called)
        release(s);
}

// Open until it is met or its time is over: a call, and what a base needs.
bool stays_open(const Talk& talk) { return talk.call != CallKind::None || talk.need; }

void date(Life& life, Talk& talk, const Time after)
{
    talk.next = life.s.now + std::max<Time>(after, 1);
    life.at(talk.next, EventKind::Talk, talk.key);
}

// ---- what a line does -----------------------------------------------------------------------------------------------

// Loads of one kind from one to another, as far as he has them.
u32 hand_over(State& s, const Index from, const Index to, const Load load, const u32 count)
{
    const u32 given = std::min(count, carried(s.pasts[from], load));
    carry(s.pasts[from], load, carried(s.pasts[from], load) - given);
    carry(s.pasts[to], load, carried(s.pasts[to], load) + given);
    return given;
}

s32 pay(Life& life, const Index from, const Index to, const s32 money)
{
    const s32 given = s32(std::min<s64>(life.s.people[from].purse, std::max(money, 0)));
    if (!given)
        return 0;
    people::earn(life, from, -given);
    people::earn(life, to, given);
    return given;
}

// It may set out for something it has read of: nobody leads it, nobody counts on it, it is not at anything.
bool free_to_go(const Life& life, const Company& c)
{
    const State& s = life.s;
    constexpr u16 bound = Flags::Held | Flags::Asked | Flags::Foreign | Flags::Stranger | Flags::Led | Flags::Hides |
        Flags::Household | Flags::Camping | Flags::Player | Flags::Resident | Flags::Awaits | Flags::Captive;
    if (!of_people(c) || c.way != Way::Stays || c.flags & bound || c.place == none)
        return false;
    return c.outing == none8 || c.place == c.home || s.places[c.place].garrison == 0;
}

// The leader of a company that reads this channel now; none when nobody does.
Index reader(const Life& life, const Company& c, const u8 channel)
{
    if (!of_people(c) || !hears(life, channel, c.community))
        return none;
    const Index leader = companies::leader(life.s, c);
    return leader != none && can_write(life, leader, false) ? leader : none;
}

// How gladly a company would go there for such an outing: what it is, what it needs, the way and what it has heard of
// it. Thousandths; 0 when it may not.
s32 gladly(const Life& life, const Index company, const Index leader, const u8 outing, const Index goal,
    const Time reach, Time& way)
{
    const State& s = life.s;
    const Company& c = s.companies[company];
    if (outing >= life.r.outings.size() || goal >= life.m.places.size())
        return 0;
    if (c.place != goal)
    {
        const u32 metres = life.m.metres(c.place, goal);
        if (metres == ~0u || !frame::may(life, company, outing, goal))
            return 0;
        way = roads::travel(life, c, metres);
    }
    else
        way = 0;
    if (way > reach)
        return 0;

    const Person& p = s.people[leader];
    const Answers& m = *g_answers;
    const auto by = [&m](const s32 value, const s32 factor) {
        return part(value, std::clamp(factor, m.factor.x, m.factor.y));
    };
    s32 glad = s32(s64(whole) * whole / (whole + s64(way) * m.hour_tires / hour));
    const s32 danger = roads::danger(life, s.known[company], life.m.places[goal].level, goal);
    glad = by(glad,
        m.safe - part(danger, m.danger_counts - people::trait(p, Trait::Courage) * m.danger_by_courage));
    if (p.calling < life.r.callings.size())
        glad = by(glad, life.r.callings[p.calling].outings[outing]);
    if (const u8 dream = s.pasts[leader].dream; dream < life.r.dreams.size())
        glad = by(glad, life.r.dreams[dream].outings[outing]);
    if (people::need(life, p, Need::Rest, s.now) > m.tired_from)
        glad = by(glad, m.tired);
    if (people::need(life, p, Need::Food, s.now) > m.hungry_from)
        glad = by(glad, m.hungry);
    if (p.wounded(s.now))
        glad = by(glad, m.wounded);
    return glad;
}

// Who answers a call, and why. Everybody makes up his mind once: another day of the same call changes nothing but who
// is free.
Index answerer(const Life& life, const Talk& talk, const Story& story, Motive& motive)
{
    const State& s = life.s;
    const Index caller = s.person(talk.cast[0]);
    if (caller == none || s.people[caller].company >= s.companies.size())
        return none;
    const Person& asks = s.people[caller];
    const Company& theirs = s.companies[asks.company];
    const u8 channel = channel_of(life, story, asks.community);
    const bool dangerous = talk.call == CallKind::Nest || talk.call == CallKind::Attacked ||
        talk.call == CallKind::Missing || talk.call == CallKind::Escort;
    const u8 outing = life.r.outing(talk.call == CallKind::Nest ? OutingKind::Hunt :
        talk.call == CallKind::Missing ? OutingKind::Missing : OutingKind::Answer);
    const Answers& m = *g_answers;

    Index best = none;
    Time shortest = never;
    for (size_t i = 0; i < s.companies.size(); ++i)
    {
        const Company& c = s.companies[i];
        if (i == asks.company || !free_to_go(life, c))
            continue;
        const Index leader = reader(life, c, channel);
        if (leader == none || (c.community != asks.community && frame::hostile(life, c, theirs)))
            continue;
        const s32 tie = read::tie(s, leader, asks.serial);
        if (tie <= -measures(life).friendship)
            continue;
        Time way = 0;
        s32 glad = gladly(life, Index(i), leader, outing, talk.place, story.reach, way);
        if (!glad || way >= shortest)
            continue;

        const Person& p = s.people[leader];
        const Past& past = s.pasts[leader];
        switch (talk.call)
        {
        case CallKind::Wounded:
            if (!carried(past, Load::Dressings))
                continue;
            break;
        case CallKind::Goods:
            if (pieces(past, talk.about) <= g_talks->few)
                continue;
            break;
        case CallKind::Sale:
            if (s32(p.purse) < talk.amount)
                continue;
            break;
        case CallKind::Comrades:
            if (c.community != asks.community || c.count > g_talks->comrades || c.flags & Flags::Protected)
                continue;
            break;
        case CallKind::Nest:
        case CallKind::Attacked:
            glad = part(glad, carried(past, Load::Rounds) ? whole : m.no_rounds);
            if (companies::fit(life, c) < m.fit_enough)
                glad = part(glad, m.too_few);
            break;
        default: break;
        }
        if (dangerous)
            glad = part(part(glad, m.by_step[std::min<u32>(c.step, Limits::steps - 1)]),
                std::max(whole + people::trait(p, Trait::Courage) * m.danger_courage, m.danger_least));

        // Why: pay, a friend, kindness, his duty. The strongest reason is the one he has.
        const bool own = c.community == asks.community;
        const s32 hours = s32(way / hour) + 1 + (dangerous ? m.danger_hours : 0);
        const s32 worth = talk.call == CallKind::Sale ? part(talk.amount, m.sale_worth) : talk.amount;
        const s32 character[u32(Motive::Duty) + 1]{0,
            part(std::min(ratio(worth, hours * m.hour_costs), m.pay_most),
                std::max(whole + people::trait(p, Trait::Greed) * m.pay_by_greed, m.pay_least) *
                    (m.pay_base + people::need(life, p, Need::Pay, s.now)) / whole),
            std::max(tie, 0) * m.by_tie,
            std::clamp(m.kind + people::trait(p, Trait::Company) * m.kind_by_company +
                people::trait(p, Trait::Loyalty) * m.kind_by_loyalty -
                people::trait(p, Trait::Greed) * m.kind_by_greed, 0, m.kind_most),
            own ? std::max(m.duty + people::trait(p, Trait::Loyalty) * m.duty_by_loyalty, m.duty_least) : 0};
        u32 why = u32(Motive::Pay);
        s32 sum = 0;
        for (u32 k = u32(Motive::Pay); k <= u32(Motive::Duty); ++k)
        {
            sum += character[k];
            if (character[k] > character[why])
                why = k;
        }
        const s32 chance =
            part(part(glad, (character[why] * m.strongest + sum) / (m.strongest + 1)), life.r.limit.answer_chance);
        Dice dice{s.seed ^ 0x616e73776572ull, c.key, talk.key};
        if (!dice.chance(std::min(chance, m.chance_most)))
            continue;
        shortest = way;
        best = Index(i);
        motive = Motive(why);
    }
    return best;
}

// Those who read a line may set out because of it.
void stir(Life& life, const u32 key, const Stir& row, const u8 channel, const Serial speaker, const Index place)
{
    State& s = life.s;
    const Talk* const talk = keyed(s, key);
    const Index from = s.person(speaker);
    if (!talk || from == none)
        return;
    const u8 community = s.people[from].community;
    const Index theirs = s.people[from].company;
    const std::span<const Term> terms = terms_of(life, row.first_term, row.terms);
    const Entry* const entry = s.entry(talk->entry);
    Index goal = place;
    OutingKind kind = OutingKind::Go;
    switch (row.what)
    {
    case Move::Trade:
        kind = OutingKind::Trade;
        if (goal == none || !(life.m.places[goal].kinds & Kinds::Base))
            goal = s.people[from].home;
        break;
    case Move::Search: kind = OutingKind::Search; break;
    case Move::Hunt:
        kind = OutingKind::Hunt;
        if (goal != none && !(life.m.places[goal].kinds & Kinds::Lair))
            goal = lair_near(life, goal, measures(life).near_lair);
        break;
    case Move::Waylay:
        kind = OutingKind::Toll;
        if (theirs < s.companies.size())
        {
            const Company& c = s.companies[theirs];
            goal = c.goal != none ? c.goal : c.place != c.home ? c.home : c.place;
        }
        break;
    case Move::Guard: // (Of its own household.)
        if (Dice{s.seed ^ 0x6775617264ull, key, speaker}.chance(row.chance))
            days::man(life, s.people[from].home);
        return;
    default: break;
    }
    const u8 outing = kind == OutingKind::Go ? none8 : life.r.outing(kind);
    if (kind != OutingKind::Go && (goal == none || outing == none8))
        return;

    struct Ready
    {
        Time way = 0;
        u32 key = 0;
        Index company = none;
    };
    const Stirs& m = *g_stirs;
    xr_vector<Ready> ready;
    for (size_t i = 0; i < s.companies.size(); ++i)
    {
        const Company& c = s.companies[i];
        const Index leader = i == theirs ? none : reader(life, c, channel);
        if (leader == none)
            continue;
        const Person& p = s.people[leader];
        const bool enemies = theirs < s.companies.size() ? frame::hostile(life, c, s.companies[theirs]) :
            frame::hostile(life, c.community, community);
        const s32 tie = read::tie(s, leader, speaker);
        Time way = 0;
        s32 chance = part(row.chance, std::max(whole + tie * m.by_tie, m.least));
        switch (row.what)
        {
        case Move::Avoid:
            if (c.way != Way::Walks || c.goal != goal || goal == none ||
                c.flags & (Flags::Held | Flags::Led | Flags::Player | Flags::Captive) || c.urgency < Urgency::Need ||
                (enemies && tie <= 0))
                continue;
            chance = part(chance, std::max(whole - people::trait(p, Trait::Courage) * m.avoids_by_courage, m.least));
            break;
        case Move::Home:
        {
            const bool out = c.outing < life.r.outings.size() && c.home != none && c.place != c.home &&
                c.goal != c.home && (c.way == Way::Walks || c.way == Way::Stays) && c.urgency >= Urgency::Need;
            constexpr u16 stays = Flags::Held | Flags::Led | Flags::Player | Flags::Hides | Flags::Awaits |
                Flags::Captive;
            if (!out || c.flags & stays || enemies)
                continue;
            chance = part(chance, std::max(whole - people::trait(p, Trait::Courage) * m.home_by_courage, m.least));
            break;
        }
        case Move::Join:
        {
            if (c.community != community || theirs >= s.companies.size() || !free_to_go(life, c) ||
                c.count + s.companies[theirs].count > life.r.communities[community].most + m.joins_over ||
                (c.flags | s.companies[theirs].flags) & (Flags::Protected | Flags::Online | Flags::Asked | Flags::Held))
                continue;
            // They meet at the home of the others (companies::merge).
            if (c.place != s.companies[theirs].place)
                chance = part(chance,
                    gladly(life, Index(i), leader, life.r.outing(OutingKind::Answer), s.companies[theirs].home,
                        row.reach, way));
            chance = part(chance, std::max(whole + people::trait(p, Trait::Company) * m.joins_by_company, m.least));
            break;
        }
        case Move::Pursue:
            if (!entry || !free_to_go(life, c) || tie <= 0)
                continue;
            chance = part(chance, std::max(whole + people::trait(p, Trait::Loyalty) * m.pursues_by_loyalty, m.least));
            break;
        default:
        {
            if (!free_to_go(life, c))
                continue;
            if (row.what == Move::Waylay)
            {
                const PairKind pair =
                    theirs < s.companies.size() ? frame::pair(life, c, s.companies[theirs]) : PairKind::Neutral;
                if (pair != PairKind::Prey && pair != PairKind::War)
                    continue;
                const s32 bandit = people::trait(p, Trait::Greed) + people::trait(p, Trait::Courage) -
                    people::trait(p, Trait::Loyalty);
                chance = part(row.chance, std::max(whole + bandit * m.waylays_by_character, m.least));
            }
            else if (enemies && row.what == Move::Trade)
                continue;
            else
            {
                const s32 drive = people::trait(p, row.what == Move::Hunt ? Trait::Courage : Trait::Greed);
                chance = part(chance, std::max(whole + drive * m.goes_by_trait, m.least));
            }
            chance = part(chance, gladly(life, Index(i), leader, outing, goal, row.reach, way));
            break;
        }
        }
        Dice dice{s.seed ^ 0x73746972ull, c.key, key ^ u32(&row - life.r.stirs.data()) << 16};
        if (!dice.chance(std::min(chance, m.chance_most)))
            continue;
        if (row.terms)
        {
            Talk seen = *talk;
            std::ranges::fill(seen.cast, nobody);
            seen.cast[0] = speaker;
            seen.cast[1] = p.serial;
            if (!all_hold(life, seen, terms))
                continue;
        }
        ready.push_back({way, c.key, Index(i)});
    }
    std::ranges::sort(ready, {}, [](const Ready& one) { return std::pair{one.way, one.key}; });
    const Serial spoken_of = entry && doer_of(*entry) != speaker ? doer_of(*entry) : nobody;
    for (size_t i = 0; i < ready.size() && i < row.most; ++i)
    {
        // (The tables may have moved and what was free may not be any longer.)
        const Index company = s.company_keyed(ready[i].key);
        if (company == none)
            continue;
        switch (row.what)
        {
        case Move::Avoid: companies::turn_back(life, company, goal); break;
        case Move::Home: companies::go_home(life, company); break;
        case Move::Join:
            if (const Index into = company_of(s, speaker); into != none && into != company)
                companies::merge(life, company, into);
            break;
        case Move::Pursue: journal::pursue(life, company, spoken_of); break;
        default:
        {
            const Outing& act = life.r.outings[outing];
            if (free_to_go(life, s.companies[company]) && s.companies[company].place != goal)
                companies::set_out(life, company, goal, outing, Urgency::Wish, act.stay_least);
            break;
        }
        }
    }
}

// Whoever reads it knows it: the roads and places of his choices, and what became of somebody he cares for.
void tell(Life& life, const u32 number, const u8 channel, const Serial speaker)
{
    State& s = life.s;
    const Entry* const found = s.entry(number);
    if (!found)
        return;
    const Entry entry = *found;
    for (size_t i = 0; i < s.companies.size(); ++i)
    {
        if (reader(life, s.companies[i], channel) == none)
            continue;
        auto& known = s.known[i].entries;
        if (std::ranges::find(known, number) != std::end(known))
            continue;
        std::copy_backward(std::begin(known), std::end(known) - 1, std::end(known));
        known[0] = number;
    }
    for (size_t i = 0; i < s.places.size(); ++i)
        if (life.m.places[i].kinds & Kinds::Base && hears(life, channel, s.places[i].owner))
            places::know(life, Index(i), number);
    xr_vector<Serial> concerned;
    for (size_t i = 0; i < s.people.size(); ++i)
    {
        const Person& p = s.people[i];
        if (p.alive() && p.serial != speaker && p.marks & Marks::Radio && hears(life, channel, p.community) &&
            (std::abs(read::tie(s, Index(i), entry.who)) >= measures(life).friendship ||
                std::abs(read::tie(s, Index(i), entry.whom)) >= measures(life).friendship))
            concerned.push_back(p.serial);
    }
    for (const Serial serial : concerned)
        if (const Index i = s.person(serial); i != none)
            people::hear(life, i, entry, Part::Told);
}

void take_effect(Life& life, const u32 key, const Effect& effect)
{
    State& s = life.s;
    Talk* const talk = keyed(s, key);
    if (!talk)
        return;
    if (effect.what == Deed::Mark)
    {
        for (u32 role = 0; role < Limits::roles; ++role)
            if (const Index i = s.person(talk->cast[role]); i != none)
                talk->marks[role] = read::tally(s.pasts[i], Tally(effect.row));
        return;
    }
    const Serial one = talk->cast[effect.a], other = talk->cast[effect.b];
    const Index a = s.person(one), b = s.person(other);
    if (a == none)
        return;
    const Index with = s.people[a].company;
    const bool led = with < s.companies.size() &&
        s.companies[with].flags & (Flags::Held | Flags::Asked | Flags::Protected | Flags::Player | Flags::Resident);
    switch (effect.what)
    {
    case Deed::Tie:
    {
        const TieKind kind = effect.amount < 0 ? TieKind::Foe : TieKind::Friend;
        people::tie(life, a, other, kind, effect.amount);
        if (b != none)
            people::tie(life, b, one, kind, effect.amount / g_talks->tie_back_part);
        break;
    }
    case Deed::Kind:
        people::tie(life, a, other, TieKind(effect.row),
            TieKind(effect.row) == TieKind::Foe ? -g_ties->story : g_ties->story);
        break;
    case Deed::Pay:
        if (b != none)
            pay(life, a, b, effect.amount);
        break;
    case Deed::Visit:
    {
        const Index goal = place_of(s, other);
        const u8 outing = life.r.outing(OutingKind::Answer);
        if (goal == none || with >= s.companies.size() || !free_to_go(life, s.companies[with]) ||
            s.companies[with].place == goal || outing == none8 || !frame::may(life, with, outing, goal))
            break;
        companies::set_out(life, with, goal, outing, Urgency::Wish, life.r.outings[outing].stay_least);
        break;
    }
    case Deed::Pursue:
        if (with < s.companies.size() && !led)
            journal::pursue(life, with, other);
        break;
    case Deed::Dream:
        people::dream(life, a, u8(effect.row));
        break;
    case Deed::Loads:
        if (b != none)
            hand_over(s, a, b, Load(effect.row), u32(std::max(effect.amount, 0)));
        break;
    case Deed::Quit:
        if (with < s.companies.size() && !led && s.companies[with].count > 1 && s.companies[with].way == Way::Stays)
            people::join(life, a, s.people[a].community, none);
        break;
    case Deed::Join:
        if (b != none && !led && s.people[a].community == s.people[b].community && place_of(s, one) != none &&
            place_of(s, one) == place_of(s, other))
            people::join(life, a, s.people[a].community, s.people[b].company);
        break;
    case Deed::Remember:
        journal::write(life, {.kind = EntryKind(effect.row), .weight = g_weights->story_told, .place = place_of(s, one),
            .who = one, .whom = other, .amount = effect.amount});
        break;
    case Deed::Mark: break;
    }
}

u32 variant(Life& life, const Talk& talk, const u32 remark)
{
    const Remark& line = life.r.remarks[remark];
    for (u32 i = 0; i < line.voices; ++i)
    {
        const Voice& voice = life.r.voices[line.first_voice + i];
        if (!all_hold(life, talk, terms_of(life, voice.first_term, voice.terms)))
            continue;
        Dice dice{life.s.seed ^ 0x766f696365ull, talk.key, remark};
        return voice.words.first + dice.below(voice.words.count);
    }
    const Words& words = line.words;
    if (words.count < 2)
        return words.first;
    u32& used = life.s.words_used[remark];
    const u32 count = std::min<u32>(words.count, 32), all = count == 32 ? ~0u : (1u << count) - 1;
    if ((used & all) == all)
        used = 0;
    Dice dice{life.s.seed ^ 0x776f726473ull, talk.key, remark};
    u32 skip = dice.below(count - u32(std::popcount(used & all)));
    for (u32 i = 0; i < count; ++i)
    {
        if (used >> i & 1)
            continue;
        if (!skip--)
        {
            used |= 1u << i;
            return words.first + i;
        }
    }
    return words.first;
}

// Somebody writes a line, and the world has it.
void say(Life& life, const u32 key, const u32 index)
{
    State& s = life.s;
    const Remark& remark = life.r.remarks[index];
    const Talk* const talk = keyed(s, key);
    if (!talk)
        return;
    const Story& story = life.r.stories[talk->row];
    const Serial speaker = talk->cast[remark.role];
    const Index writer = s.person(speaker);
    if (writer == none)
        return;

    Said line;
    line.number = s.air.next_said++;
    line.time = s.now;
    line.who = speaker;
    line.to = remark.to < Limits::roles ? talk->cast[remark.to] : nobody;
    line.talk = key;
    line.text = variant(life, *talk, index);
    std::ranges::copy(talk->cast, line.cast);
    line.place = talk->place;
    line.channel = channel_of(life, story, s.people[writer].community);
    line.loud = story.loud;
    line.direct = story.direct;
    line.amount = talk->amount;
    line.about = talk->about;
    line.flags = talk->is;
    line.vertex = talk->vertex;
    if (const Entry* const entry = s.entry(talk->entry); entry && talk->call == CallKind::None)
    {
        line.about = entry->about;
        line.amount = entry->amount;
        line.flags = entry->flags & (EntryFlags::Beasts | EntryFlags::Community | EntryFlags::Company);
        // (Who was robbed of money alone has lost no goods.)
        const bool of_goods = entry->kind == EntryKind::Delivered || entry->kind == EntryKind::CaravanLost ||
            entry->kind == EntryKind::Ordered || entry->kind == EntryKind::Robbed;
        if (of_goods && entry->about < Limits::goods)
            line.flags |= EntryFlags::Good;
        line.place = entry->place;
        line.vertex = entry->vertex;
    }
    if (line.place == none && line.vertex == none)
        std::tie(line.place, line.vertex) = where_is(s, speaker);
    if (s.said.size() >= Limits::said)
        s.said.erase(s.said.begin(), s.said.begin() + Limits::said / 8);
    s.said.push_back(line);
    life.intend_person(writer, intent::Say{line.number});

    const u32 entry = talk->entry;
    for (u32 i = 0; i < remark.effects; ++i)
        take_effect(life, key, life.r.effects[remark.first_effect + i]);
    if (story.direct)
        return;
    if (remark.tells && entry)
        tell(life, entry, line.channel, speaker);
    for (u32 i = 0; i < remark.stirs; ++i)
        stir(life, key, life.r.stirs[remark.first_stir + i], line.channel, speaker, line.place);
}

// ---- how a talk goes on ---------------------------------------------------------------------------------------------

struct Lines // of a story with one number
{
    u32 first = 0, count = 0;
};
Lines lines_of(const Life& life, const Story& story, const u8 step)
{
    Lines found;
    for (u32 i = story.first_remark; i < u32(story.first_remark) + story.remarks; ++i)
        if (life.r.remarks[i].step == step)
        {
            if (!found.count++)
                found.first = i;
        }
    return found;
}

// The line of a turn, when there is one that fits and somebody to write it.
bool say_turn(Life& life, const u32 key, const u8 turn)
{
    const Talk* const talk = keyed(life.s, key);
    if (!talk)
        return false;
    const Lines lines = lines_of(life, life.r.stories[talk->row], turn);
    for (u32 i = lines.first; i < lines.first + lines.count; ++i)
    {
        const Remark& remark = life.r.remarks[i];
        const Index writer = life.s.person(talk->cast[remark.role]);
        if (writer == none || !can_write(life, writer, true) ||
            !all_hold(life, *talk, terms_of(life, remark.first_term, remark.terms)))
            continue;
        say(life, key, i);
        return true;
    }
    return false;
}

// Dates the line that is due after one was said or passed over; ends the talk when there is none.
void go_on(Life& life, const u32 key)
{
    Talk* const talk = keyed(life.s, key);
    if (!talk)
        return;
    const Lines lines = lines_of(life, life.r.stories[talk->row], talk->step);
    if (!lines.count)
    {
        if (!stays_open(*talk))
            finish(life, key);
        return;
    }
    const Remark& next = life.r.remarks[lines.first];
    Dice dice{life.s.seed ^ 0x70617573ull, key, talk->step - 1u};
    if (!stays_open(*talk))
        talk->until = 0;
    date(life, *talk, Time(dice.between(s32(next.least), s32(std::max(next.least, next.most)))));
}

// The next line by its number. False when it was not said: nobody to say it, or what it waits for has not come.
bool next_line(Life& life, const u32 key)
{
    State& s = life.s;
    Talk* const talk = keyed(s, key);
    if (!talk)
        return false;
    const Story& story = life.r.stories[talk->row];
    const Lines lines = lines_of(life, story, talk->step);
    if (!lines.count)
        return false;
    const u8 passed = life.r.remarks[lines.first].passed;
    bool sleeps = false;
    Time patience = 0;
    for (u32 i = lines.first; i < lines.first + lines.count; ++i)
    {
        const Remark& remark = life.r.remarks[i];
        const std::span<const Term> terms = terms_of(life, remark.first_term, remark.terms);
        patience = std::max(patience, remark.patience);
        const bool new_one = talk->cast[remark.role] == nobody;
        if (new_one)
        {
            if (!time_for(life, *talk, terms))
                continue;
            const Index first = s.person(talk->cast[0]);
            const u8 channel = first == none ? none8 : channel_of(life, story, s.people[first].community);
            xr_vector<Index> all = writers(life, false);
            std::erase_if(all, [&](const Index p) { return !hears(life, channel, s.people[p].community); });
            Dice dice{s.seed ^ 0x7265706c79ull, key, i};
            if (choose(life, *talk, all, terms_of(life, story.first_term, story.terms), terms, remark.role, dice) ==
                none)
                continue;
        }
        const Index writer = s.person(talk->cast[remark.role]);
        if (writer == none)
            continue;
        if (!can_write(life, writer, false))
        {
            sleeps = true;
            continue;
        }
        if (!all_hold(life, *talk, terms))
            continue;
        talk->step = remark.next;
        const bool ends = remark.ends;
        // What goes on for days takes its share of the stories of a day.
        if (story.slow)
            s.air.story = std::max(s.air.story, s.now + life.r.limit.air_story / g_talks->slow_part);
        say(life, key, i);
        if (ends)
            finish(life, key);
        else
            go_on(life, key);
        return true;
    }
    if (stays_open(*talk))
    {
        talk->step = passed;
        return false;
    }
    if (!talk->until)
        talk->until = s.now + std::max<Time>(patience, sleeps ? g_talks->asleep : 0);
    if (s.now < talk->until)
    {
        date(life, *talk,
            std::clamp<Time>((talk->until - s.now) / g_talks->looks, g_talks->look_again.x, g_talks->look_again.y));
        return false;
    }
    // Nobody waits for ever: without what a line waited for the story is over, any other line is passed over.
    if (patience)
    {
        finish(life, key);
        return false;
    }
    talk->step = passed;
    go_on(life, key);
    return false;
}

// Somebody of the cast has died or gone. Whoever has heard of a death says so; the others wait for word of him, ask
// around at last, and speak of the silence when nobody knows anything. That is the end.
void mourn(Life& life, const u32 key)
{
    State& s = life.s;
    Talk* const talk = keyed(s, key);
    const Story& story = life.r.stories[talk->row];
    const auto was_of_it = [&](const Serial who) {
        return who != nobody && std::ranges::find(talk->cast, who) != std::end(talk->cast) && s.person(who) == none;
    };
    const auto of_a_death = [&](const Memory& memory) {
        const Entry* const entry = memory.entry ? s.entry(memory.entry) : nullptr;
        const bool told = entry && was_of_it(victim_of(*entry)) &&
            (journal::of_death(entry->kind) || entry->kind == EntryKind::Turned);
        return told ? entry : nullptr;
    };
    const auto knows = [&](const Index person) {
        return std::ranges::any_of(s.pasts[person].memories, of_a_death);
    };
    const auto saw_him_off = [&](const Index person) {
        return std::ranges::any_of(s.pasts[person].memories, [&](const Memory& memory) {
            const Entry* const entry = memory.entry ? s.entry(memory.entry) : nullptr;
            return entry && entry->kind == EntryKind::Left && was_of_it(entry->who);
        });
    };
    // The first line of `turn` that one of those who are left may write; false when there is none now.
    const auto say_one = [&](const u8 turn, const auto& may) {
        const Lines lines = lines_of(life, story, turn);
        for (u32 i = lines.first; i < lines.first + lines.count; ++i)
        {
            const Remark& remark = life.r.remarks[i];
            const Index writer = s.person(talk->cast[remark.role]);
            if (writer == none || !may(writer) || !can_write(life, writer, false) ||
                !all_hold(life, *talk, terms_of(life, remark.first_term, remark.terms)))
                continue;
            say(life, key, i);
            return true;
        }
        return false;
    };

    if (!(talk->flags & TalkFlags::Mourns))
    {
        talk->flags |= TalkFlags::Mourns;
        talk->until = s.now + (story.slow ? measures(life).mourned : g_talks->mourned);
    }
    if (say_one(Turns::Dead, knows))
        return finish(life, key);
    const bool anybody = std::ranges::any_of(talk->cast, [&](const Serial one) { return s.person(one) != none; });
    const bool has_word = lines_of(life, story, Turns::Dead).count || lines_of(life, story, Turns::Silence).count;
    if (anybody && has_word && s.now < talk->until)
        return date(life, *talk, g_talks->news_waits);

    // What anybody at all remembers of it has come to him by now.
    const Entry* word = nullptr;
    for (size_t i = 0; i < s.people.size() && !word; ++i)
        if (s.people[i].alive())
            for (const Memory& memory : s.pasts[i].memories)
                if ((word = of_a_death(memory)))
                    break;
    if (word)
    {
        const Entry told = *word;
        for (const Serial one : talk->cast)
            if (const Index person = s.person(one); person != none)
            {
                people::hear(life, person, told, Part::Told);
                people::remember(life, person, told.number, Part::Told, u8(g_talks->death_heard));
            }
        say_one(Turns::Dead, knows);
    }
    else
        say_one(Turns::Silence, [&](const Index person) { return !saw_him_off(person); });
    finish(life, key);
}

bool lost_somebody(const State& s, const Talk& talk)
{
    // (Whom an event is about may be dead from the beginning; for him who was on his way another comes.)
    const u32 roles = stays_open(talk) ? 1 : talk.entry ? 2 : Limits::roles;
    for (u32 role = 0; role < roles; ++role)
        if (talk.cast[role] != nobody && talk.cast[role] != the_player && s.person(talk.cast[role]) == none)
            return true;
    return false;
}

// Whom the matter names is there, when the file counts on him.
bool all_known(const Story& story, const Talk& talk)
{
    const u32 given = story.on ? 1u << 2 | 1u << 3 : story.event ? 1u << 3 : 0;
    for (u32 role = 0; role < Limits::roles; ++role)
        if (in(given & story.cast, role) && talk.cast[role] == nobody)
            return false;
    return true;
}

// A talk begins with its first line. `writer` nobody: whoever fits. False when it cannot be cast or has no reason.
bool begin(Life& life, const Index row, const u32 entry, const Serial writer, const u32 need = 0,
    const fact::Happened* const event = nullptr)
{
    State& s = life.s;
    const Story& story = life.r.stories[row];
    if (s.talks.size() >= std::min(life.r.limit.air_talks, Limits::talks))
        return false;
    Talk talk;
    talk.key = s.air.next_talk;
    talk.row = row;
    talk.entry = entry;
    talk.need = need;
    talk.began = s.now;
    talk.cast[0] = writer;
    if (const Entry* const about = s.entry(entry))
    {
        talk.cast[2] = doer_of(*about);
        talk.cast[3] = victim_of(*about);
    }
    if (const auto offer = std::ranges::find(s.offers, need, &Offer::key); need && offer != s.offers.end())
    {
        const Index giver = s.person(offer->giver);
        talk.call = call_of(offer->kind);
        if (offer->kind == OfferKind::Killer || offer->kind == OfferKind::Captive)
            talk.cast[3] = offer->about;
        talk.place = offer->place;
        if (offer->kind == OfferKind::Killer) // where he is now, not where he did it
            std::tie(talk.place, talk.vertex) = where_is(s, offer->about);
        talk.about = offer->kind == OfferKind::Goods ? offer->good :
            offer->kind == OfferKind::Nest ? family_at(life, offer->place) : offer->about;
        talk.is = offer->kind == OfferKind::Goods ? EntryFlags::Good :
            offer->kind == OfferKind::Nest        ? EntryFlags::Beasts :
            offer->kind == OfferKind::Missing || offer->kind == OfferKind::Escort ? EntryFlags::Company :
                                                                                    0;
        talk.amount = giver == none ? 0 : rounded(part(s.people[giver].purse, story.pay));
    }
    if (event)
    {
        talk.cast[3] = event->whom;
        talk.about = event->about;
        talk.is = event->is;
        talk.amount = event->amount;
        std::tie(talk.place, talk.vertex) = where_is(s, event->whom == nobody ? event->who : event->whom);
    }

    // (A call has its writer, and its conditions are asked of its reason.)
    if (!all_known(story, talk) || (story.call != CallKind::None && !has_reason(life, story, talk)))
        return false;
    const std::span<const Term> terms = terms_of(life, story.first_term, story.terms);
    if (!time_for(life, talk, terms))
        return false;
    Dice dice{s.seed ^ 0x63617374ull ^ s.now, talk.key, row};
    // Whoever writes first is found among those who may write, the others among all. The one drawn first may have
    // nobody who is to him what the story asks: then another is looked for.
    const Lines lines = lines_of(life, story, 1);
    const u32 opens = lines.count ? life.r.remarks[lines.first].role : 0;
    const xr_vector<Index> may_write = writers(life, story.urgent), all = living(s);
    const auto is_cast = [&] {
        for (u32 role = 0; role < Limits::roles; ++role)
        {
            if (talk.cast[role] != nobody || (story.on && role > 1) || (story.event && role == 3))
            {
                if (!fits(life, talk, terms, role))
                    return false;
            }
            else if (in(story.cast, role) &&
                choose(life, talk, role == opens ? may_write : all, terms, {}, role, dice) == none)
                return false;
        }
        return true;
    };
    const Talk known = talk;
    for (u32 tries = 1; !is_cast(); ++tries, talk = known)
        if (tries == g_talks->castings)
            return false;
    u32 first = ~0u;
    for (u32 i = lines.first; i < lines.first + lines.count && first == ~0u; ++i)
        if (all_hold(life, talk, terms_of(life, life.r.remarks[i].first_term, life.r.remarks[i].terms)))
            first = i;
    if (const Index opener = s.person(talk.cast[opens]);
        first == ~0u || opener == none || (need && !can_write(life, opener, true)))
        return false;

    if (stays_open(talk))
    {
        talk.flags |= u16(TalkFlags::Asks | (will_cheat(life, talk) ? TalkFlags::Cheats : 0));
        talk.until = s.now +
            std::clamp<Time>(story.reach * g_talks->reaches, measures(life).call_least, measures(life).call_most);
        if (const Index company = company_of(s, talk.cast[0]); company < s.companies.size() && !need)
            s.companies[company].flags |= Flags::Awaits;
    }
    if (const auto offer = std::ranges::find(s.offers, need, &Offer::key); need && offer != s.offers.end())
        offer->pay = talk.amount; // what is said over the air is what is paid
    talk.step = life.r.remarks[first].next;
    ++s.air.next_talk;
    s.stories_at[row] = s.now;
    s.talks.push_back(talk);
    if (const auto it = std::ranges::lower_bound(s.journal, entry, {}, &Entry::number);
        it != s.journal.end() && it->number == entry)
        it->flags |= EntryFlags::Talked;
    const bool ends = life.r.remarks[first].ends;
    say(life, talk.key, first);
    if (Talk* const now = keyed(s, talk.key); now && now->call != CallKind::None && !now->need)
        make_offer(life, *now);
    if (Talk* const now = keyed(s, talk.key); now && stays_open(*now))
        date(life, *now, Time(roll(dice, g_talks->answer_first)));
    else if (ends)
        finish(life, talk.key);
    else
        go_on(life, talk.key);
    return true;
}

// ---- how a call ends ------------------------------------------------------------------------------------------------

void met(Life& life, const u32 key, const Serial by)
{
    State& s = life.s;
    Talk* const talk = keyed(s, key);
    if (!talk || talk->flags & TalkFlags::Done)
        return;
    const bool cheats = talk->flags & TalkFlags::Cheats && talk->amount && by != the_player;
    const CallKind call = talk->call;
    const s32 amount = talk->amount;
    const Serial caller = talk->cast[0];
    end_offer(life, *talk);
    talk->flags = u16((talk->flags & (TalkFlags::Own | TalkFlags::Owes)) | TalkFlags::Done);
    talk->cast[1] = by;
    const bool owes = talk->flags & TalkFlags::Owes;
    release(s);
    const Index one = s.person(caller), other = s.person(by);
    if (one == none)
        return finish(life, key);

    const bool saved = call == CallKind::Wounded || call == CallKind::Attacked || call == CallKind::Missing;
    // To the player the game has given it out of nothing; what he paid himself lies in the purse already.
    if (by == the_player && !owes)
        people::earn(life, one, -std::max(amount, 0));
    else if (call != CallKind::Sale && other != none && !cheats)
        pay(life, one, other, amount);
    people::tie(life, one, by, saved ? TieKind::Saviour : TieKind::Friend,
        saved ? g_ties->call_saved : g_ties->call_met);
    if (saved && other != none)
        s.pasts[other].saved = u16(std::min<u32>(s.pasts[other].saved + 1, 0xffff));
    const Index place = place_of(s, caller);
    if (cheats && other != none)
    {
        people::tie(life, other, caller, TieKind::Foe, g_ties->caller_cheated);
        journal::write(life, {.kind = EntryKind::Cheated, .cause = Cause::Person,
            .weight = g_weights->call_cheated, .place = place, .who = caller, .whom = by, .amount = amount});
    }
    else
    {
        if (other != none)
            people::tie(life, other, caller, TieKind::Friend, g_ties->caller_met);
        const bool trade = call == CallKind::Sale || call == CallKind::Goods;
        journal::write(life, {.kind = trade ? EntryKind::Dealt : EntryKind::Answered,
            .cause = by == the_player ? Cause::Player : Cause::Person,
            .weight = saved ? g_weights->call_saved : g_weights->call_met, .place = place, .who = by, .whom = caller,
            .amount = amount});
    }
    say_turn(life, key, by == the_player ? Turns::Stranger : cheats ? Turns::Cheated : Turns::Met);
    if (Talk* const still = keyed(s, key))
        date(life, *still, measures(life).kept_after);
}

// He who was on his way will not come: another may.
void late(Life& life, const u32 key)
{
    Talk* const talk = keyed(life.s, key);
    if (!talk)
        return;
    talk->flags = u16((talk->flags & ~(TalkFlags::Coming | TalkFlags::Together)) | TalkFlags::Asks);
    talk->helper = 0;
    say_turn(life, key, Turns::Late);
    if (Talk* const still = keyed(life.s, key))
    {
        still->cast[1] = nobody;
        still->motive = Motive::None;
        date(life, *still, measures(life).asks_again);
    }
}

// Whether who promised it is still at it.
bool still_comes(const Life& life, const Talk& talk)
{
    const State& s = life.s;
    const Index i = s.company_keyed(talk.helper);
    if (i == none || s.companies[i].outing >= life.r.outings.size())
        return false;
    const Company& c = s.companies[i];
    const OutingKind kind = life.r.outings[c.outing].kind;
    if (talk.call == CallKind::Nest || talk.call == CallKind::Missing)
        return (kind == OutingKind::Hunt || kind == OutingKind::Missing) &&
            (c.goal == talk.place || c.place == talk.place);
    return kind == OutingKind::Answer && c.purpose == talk.key && !(c.flags & Flags::Home);
}

void seek(Life& life, const u32 key)
{
    State& s = life.s;
    Talk* const talk = keyed(s, key);
    const Story& story = life.r.stories[talk->row];
    Motive motive = Motive::None;
    // What a base lacks its caravans bring, or the player.
    const bool searches = talk->call == CallKind::Nest || talk->call == CallKind::Missing;
    const bool by_people = searches || own_call(*talk);
    const Index company = by_people ? answerer(life, *talk, story, motive) : none;
    if (company == none)
        return date(life, *talk, measures(life).asks_again);

    const u32 helper = s.companies[company].key;
    const Index leader = companies::leader(s, s.companies[company]);
    const u8 outing = life.r.outing(talk->call == CallKind::Nest ? OutingKind::Hunt :
        talk->call == CallKind::Missing ? OutingKind::Missing : OutingKind::Answer);
    talk->helper = helper;
    talk->cast[1] = s.people[leader].serial;
    talk->motive = motive;
    talk->flags = u16((talk->flags & ~TalkFlags::Asks) | TalkFlags::Coming);
    const Index goal = talk->place;
    const u32 about = talk->about;
    const bool missing = talk->call == CallKind::Missing;
    date(life, *talk, measures(life).asks_again);
    say_turn(life, key, Turns::Coming);
    if (s.companies[company].place == goal && !searches)
    {
        s.companies[company].purpose = key;
        return arrived(life, company);
    }
    companies::set_out(life, company, goal, outing, Urgency::Wish, life.r.outings[outing].stay_least);
    if (const Index still = s.company_keyed(helper); still != none && s.companies[still].way != Way::Gone)
        s.companies[still].purpose = missing ? about : key;
}

void call_on(Life& life, const u32 key)
{
    State& s = life.s;
    Talk* talk = keyed(s, key);
    const Index caller = company_of(s, talk->cast[0]);
    if (talk->need)
    {
        const auto offer = std::ranges::find(s.offers, talk->need, &Offer::key);
        if (offer == s.offers.end() || offer->over)
            return finish(life, key);
    }
    if (talk->flags & TalkFlags::Together)
    {
        // On the way with him: it is done once he is at home.
        const bool there = caller < s.companies.size() && s.companies[caller].place != none &&
            s.companies[caller].place == s.companies[caller].home;
        if (!there && s.now < talk->until)
            return date(life, *talk, measures(life).asks_again);
        const Serial by = talk->cast[1];
        if (const Index helper = s.company_keyed(talk->helper); helper != none)
            companies::part(life, helper);
        return there ? met(life, key, by) : finish(life, key);
    }
    if (talk->flags & TalkFlags::Coming)
    {
        if (still_comes(life, *talk))
            return date(life, *talk, measures(life).asks_again);
        return late(life, key);
    }
    // He is no longer where he asked from, or it is over by itself.
    const bool stands = !own_call(*talk) || talk->call == CallKind::Nest || talk->call == CallKind::Missing ||
        (caller < s.companies.size() && s.companies[caller].place == talk->place &&
            (talk->call != CallKind::Attacked || s.companies[caller].way == Way::Fights));
    if (!stands)
        return finish(life, key);
    if (talk->flags & TalkFlags::Taken)
    {
        if (s.now < talk->until)
            return date(life, *talk, measures(life).asks_again);
        talk->flags = u16((talk->flags & ~TalkFlags::Taken) | TalkFlags::Asks);
        talk->until = s.now + measures(life).call_least;
    }
    if (s.now >= talk->until)
    {
        const Serial who = talk->cast[0];
        say_turn(life, key, Turns::Nobody);
        if (talk = keyed(s, key); talk && own_call(*talk) && talk->call != CallKind::Visit)
            journal::write(life, {.kind = EntryKind::Unanswered, .weight = g_weights->call_unanswered,
                .place = place_of(s, who), .who = who});
        return finish(life, key);
    }
    // Others may put in a word before somebody goes.
    if (lines_of(life, life.r.stories[talk->row], talk->step).count)
    {
        next_line(life, key);
        if (talk = keyed(s, key); !talk)
            return;
    }
    seek(life, key);
}

// ---- what there is to write about -----------------------------------------------------------------------------------

bool rested(const Life& life, const Index row)
{
    const State& s = life.s;
    const Time told = s.stories_at[row];
    if (told && (life.r.stories[row].rest == never || since(s.now, told) < life.r.stories[row].rest))
        return false;
    return std::ranges::none_of(s.talks, [&](const Talk& talk) { return talk.row == row; });
}

// What has never been told comes first, then what still has other words; the rest when there is nothing else.
s32 fresh(const Life& life, const Index row)
{
    const Story& story = life.r.stories[row];
    if (!life.s.stories_at[row])
        return story.weight;
    const Lines lines = lines_of(life, story, 1);
    bool new_words = false;
    for (u32 i = lines.first; i < lines.first + lines.count; ++i)
        new_words |= std::popcount(life.s.words_used[i]) < life.r.remarks[i].words.count;
    return part(story.weight, new_words ? g_talks->with_new_words : g_talks->with_old_words);
}

// Told because people are what they are, not because something happened or is needed.
bool uncaused(const Story& story)
{
    return !story.on && !story.offer && !story.event && story.call == CallKind::None;
}
bool is_cry(const Story& story)
{
    return story.urgent && !story.on && !story.event && story.call != CallKind::None;
}

bool begin_uncaused(Life& life)
{
    const State& s = life.s;
    u32 going_on = 0;
    for (const Talk& talk : s.talks)
        going_on += talk.row < life.r.stories.size() && life.r.stories[talk.row].slow;
    const bool enough = going_on >= life.r.limit.air_stories;
    xr_vector<Index> rows;
    xr_vector<s32> weights;
    for (size_t i = 0; i < life.r.stories.size(); ++i)
        if (const Story& story = life.r.stories[i];
            uncaused(story) && !(story.slow && enough) && rested(life, Index(i)))
            rows.push_back(Index(i)), weights.push_back(fresh(life, Index(i)));
    Dice dice = life.dice(of_air | 1, 0);
    for (u32 tries = 0; tries < g_talks->uncaused_tried; ++tries)
    {
        const u32 drawn = dice.among(weights);
        if (drawn >= rows.size())
            return false;
        weights[drawn] = 0;
        if (begin(life, rows[drawn], 0, nobody))
            return true;
    }
    return false;
}

// One of the offers made since the last that was told of. Of the rest whoever comes to the base hears there.
bool need(Life& life)
{
    State& s = life.s;
    xr_vector<Offer> needs;
    for (const Offer& offer : s.offers)
        if (offer.key > s.air.offers && !offer.over && !offer.taken && s.person(offer.giver) != none &&
            !std::ranges::contains(s.talks, offer.key, &Talk::need))
            needs.push_back(offer);
    if (needs.empty())
        return false;
    Dice dice = life.dice(of_air | 5, 0);
    const Offer offer = needs[dice.below(u32(needs.size()))];
    s.air.offers = s.next_offer - 1;
    xr_vector<Index> rows;
    xr_vector<s32> weights;
    for (size_t row = 0; row < life.r.stories.size(); ++row)
        if (in(life.r.stories[row].offer, u32(offer.kind)) && rested(life, Index(row)))
            rows.push_back(Index(row)), weights.push_back(fresh(life, Index(row)));
    for (u32 drawn = dice.among(weights); drawn < rows.size(); drawn = dice.among(weights))
    {
        weights[drawn] = 0;
        if (begin(life, rows[drawn], 0, offer.giver, offer.key))
            return true;
    }
    return false;
}

bool matter(Life& life)
{
    State& s = life.s;
    struct Matter
    {
        Index row = none;
        Serial writer = nobody;
        u32 entry = 0;
    };
    xr_vector<Matter> matters;
    xr_vector<s32> weights;
    const xr_vector<Index> all = writers(life, false);

    // What each of them has in mind of late.
    struct Mind
    {
        Index person = none;
        const Entry* entry = nullptr;
    };
    xr_vector<Mind> minds;
    const auto is_news = [&](const Entry& entry) {
        const Time age = since(s.now, entry.time);
        return age >= life.r.limit.air_least && age < life.r.limit.air_news && !(entry.flags & EntryFlags::Talked);
    };
    for (const Index i : all)
        for (const Memory& memory : s.pasts[i].memories)
            if (const Entry* const entry = memory.entry ? s.entry(memory.entry) : nullptr; entry && is_news(*entry))
                minds.push_back({i, entry});
    // An emission or a storm nobody has to be told of.
    for (const Entry& entry : s.journal)
        if ((entry.kind == EntryKind::Emission || entry.kind == EntryKind::Storm) && is_news(entry))
            for (const Index i : all)
                minds.push_back({i, &entry});
    std::ranges::stable_sort(minds, {}, [](const Mind& mind) { return mind.entry->kind; });

    Dice dice = life.dice(of_air, 0);
    for (size_t row = 0; row < life.r.stories.size(); ++row)
    {
        const Story& story = life.r.stories[row];
        if (uncaused(story) || is_cry(story) || story.offer || story.event || !rested(life, Index(row)))
            continue;
        Talk talk;
        talk.key = s.air.next_talk;
        const std::span<const Term> terms = terms_of(life, story.first_term, story.terms);
        Matter found{.row = Index(row)};
        s32 weight = fresh(life, Index(row));
        if (story.on)
        {
            u32 total = 0;
            for (const Mind& mind : std::ranges::equal_range(
                     minds, EntryKind(story.on), {}, [](const Mind& one) { return one.entry->kind; }))
            {
                talk.entry = mind.entry->number;
                talk.cast[0] = s.people[mind.person].serial;
                talk.cast[1] = nobody;
                talk.cast[2] = doer_of(*mind.entry);
                talk.cast[3] = victim_of(*mind.entry);
                if (!all_known(story, talk) || !time_for(life, talk, terms) || !fits(life, talk, terms, 0) ||
                    !fits(life, talk, terms, 2) || !fits(life, talk, terms, 3) ||
                    (story.call != CallKind::None && !has_reason(life, story, talk)))
                    continue;
                const u32 share = g_talks->matter_base + mind.entry->weight;
                total += share;
                if (dice.below(total) < share)
                    found.writer = talk.cast[0], found.entry = talk.entry,
                    weight = part(fresh(life, Index(row)),
                            g_talks->matter_weight + mind.entry->weight * g_talks->matter_by_weight);
            }
        }
        else if (time_for(life, talk, terms))
        {
            // A call is made by whoever has a reason for it.
            xr_vector<Index> reasons;
            for (const Index i : all)
            {
                Talk asks = talk;
                asks.cast[0] = s.people[i].serial;
                if (has_reason(life, story, asks))
                    reasons.push_back(i);
            }
            if (const Index i = choose(life, talk, reasons, terms, {}, 0, dice); i != none)
                found.writer = s.people[i].serial;
        }
        if (found.writer == nobody)
            continue;
        matters.push_back(found);
        weights.push_back(std::max(weight, 1));
    }
    for (u32 tries = 0; tries < g_talks->matters_tried; ++tries)
    {
        const u32 drawn = dice.among(weights);
        if (drawn >= matters.size())
            return false;
        weights[drawn] = 0;
        if (begin(life, matters[drawn].row, matters[drawn].entry, matters[drawn].writer))
            return true;
    }
    return false;
}

// Whoever is hurt in a company is dressed; false when nobody is.
bool treat(Life& life, const Index company)
{
    State& s = life.s;
    bool any = false;
    each_member(s, s.companies[company], [&](const Index i) {
        Person& p = s.people[i];
        if (!p.wounded(s.now))
            return;
        any = true;
        p.health = std::max(p.health, u8(g_talks->dressed_to));
        p.well = std::min(p.well, s.now + life.r.limit.wound_treated / g_talks->wound_part);
        life.at(p.well, EventKind::Wound, p.serial);
        if (!(p.marks & Marks::Online))
            life.intend_person(i, intent::Hurt{p.health});
    });
    return any;
}

// Whether the player stood against the caller in a fight and not beside him.
bool against(const Life& life, const Entry& fight, const Talk& talk)
{
    const State& s = life.s;
    const Index caller = company_of(s, talk.cast[0]);
    if (caller == none || frame::hostile(life, s.player.community, s.companies[caller].community))
        return true;
    const Index a = company_of(s, fight.who), b = company_of(s, fight.whom);
    const auto of_player = [&](const Serial who, const Index company) {
        return who == the_player || (company != none && s.companies[company].flags & Flags::Player);
    };
    return (a == caller && of_player(fight.whom, b)) || (b == caller && of_player(fight.who, a));
}

// What the game has just seen may answer a call.
void settle_calls(Life& life, const Entry& entry)
{
    State& s = life.s;
    xr_vector<std::pair<u32, Serial>> done; // the key of a talk, by whom
    xr_vector<u32> over;
    for (const Talk& talk : s.talks)
    {
        // (A task the player has taken ends with his report.)
        if (talk.call == CallKind::None || talk.flags & (TalkFlags::Done | TalkFlags::Taken) || entry.time < talk.began)
            continue;
        const Index who = s.person(entry.who);
        const Index helper = talk.helper ? s.company_keyed(talk.helper) : none;
        const bool by_helper = helper != none && who != none && s.people[who].company == helper;
        const bool by_player =
            entry.who == the_player || (entry.cause == Cause::Player && entry.kind == EntryKind::NestCleared);
        switch (talk.call)
        {
        case CallKind::Nest:
            if ((entry.kind == EntryKind::NestCleared || entry.kind == EntryKind::Hunted) && entry.place == talk.place)
            {
                if (by_helper || by_player)
                    done.emplace_back(talk.key, by_player ? the_player : entry.who);
                else if (entry.kind == EntryKind::NestCleared)
                    over.push_back(talk.key);
            }
            break;
        case CallKind::Missing:
        {
            // Who was sent says whom he found; the player helps one of them. (Of the dead `whom` is the finder.)
            const bool dead = entry.kind == EntryKind::FoundDead;
            const Serial finder = dead ? entry.whom : entry.who;
            const Index lost = s.company_keyed(talk.about);
            if ((dead || entry.kind == EntryKind::Saved) && entry.flags & EntryFlags::Company &&
                entry.about == talk.about && helper != none && company_of(s, finder) == helper)
                done.emplace_back(talk.key, finder);
            else if ((entry.kind == EntryKind::Saved || entry.kind == EntryKind::Helped) && by_player && lost != none &&
                company_of(s, entry.whom) == lost)
                done.emplace_back(talk.key, the_player);
            break;
        }
        case CallKind::Wounded:
            if ((entry.kind == EntryKind::Saved || entry.kind == EntryKind::Helped) && by_player &&
                company_of(s, entry.whom) == company_of(s, talk.cast[0]) && company_of(s, entry.whom) != none)
                done.emplace_back(talk.key, the_player);
            break;
        case CallKind::Attacked:
            // Whoever stood there with him has seen who helped.
            if (entry.kind == EntryKind::Fought && s.player.place != none && s.player.place == talk.place &&
                entry.place == talk.place && !against(life, entry, talk))
                done.emplace_back(talk.key, the_player);
            break;
        default: break;
        }
    }
    for (const auto& [key, by] : done)
    {
        if (Talk* const talk = keyed(s, key); talk && by == the_player && talk->amount)
            talk->flags |= TalkFlags::Owes;
        met(life, key, by);
    }
    for (const u32 key : over)
        finish(life, key);
}
} // namespace

void size(Life& life)
{
    State& s = life.s;
    s.stories_at.resize(life.r.stories.size());
    s.words_used.resize(life.r.remarks.size());
    xr_vector<u32> gone;
    for (const Talk& talk : s.talks)
        if (talk.row >= life.r.stories.size() ||
            (talk.place != none && talk.place >= life.m.places.size()))
            gone.push_back(talk.key);
    for (const u32 key : gone)
        finish(life, key);
    std::erase_if(s.said, [&](const Said& line) { return line.text >= life.r.texts.size(); });
}

void compose(Life& life)
{
    State& s = life.s;
    size(life);
    s.air.seen = s.next_entry - 1;
    s.air.offers = s.next_offer - 1;
    Dice dice = life.dice(of_air | 2, 0);
    s.air.matter = s.now + Time(roll(dice, g_talks->first_matter));
    s.air.story = s.now + Time(roll(dice, g_talks->first_story));
    life.at(s.now + Time(roll(dice, g_talks->first)), EventKind::Air, 0);
}

void cry(Life& life, const Index company, const CallKind call)
{
    State& s = life.s;
    if (company >= s.companies.size() || s.companies[company].family != none8 ||
        s.companies[company].flags & Flags::Awaits)
        return;
    // Whoever has called in vain does not call again so soon.
    const auto in_vain = [&](const Index i) {
        return std::ranges::any_of(s.pasts[i].memories, [&](const Memory& memory) {
            const Entry* const entry = memory.entry ? s.entry(memory.entry) : nullptr;
            return entry && entry->kind == EntryKind::Unanswered && entry->who == s.people[i].serial &&
                since(s.now, entry->time) < life.r.limit.air_person;
        });
    };
    xr_vector<Serial> writers;
    each_member(s, s.companies[company], [&](const Index i) {
        if (can_write(life, i, true) && !in_vain(i))
            writers.push_back(s.people[i].serial);
    });
    xr_vector<Index> rows;
    xr_vector<s32> weights;
    for (size_t row = 0; row < life.r.stories.size(); ++row)
        if (is_cry(life.r.stories[row]) && life.r.stories[row].call == call)
            rows.push_back(Index(row)), weights.push_back(fresh(life, Index(row)));
    Dice dice = life.dice(of_air | 6, s.companies[company].key);
    for (u32 drawn = dice.among(weights); drawn < rows.size(); drawn = dice.among(weights))
    {
        weights[drawn] = 0;
        for (const Serial writer : writers)
            if (begin(life, rows[drawn], 0, writer))
                return;
    }
}

void tick(Life& life)
{
    State& s = life.s;
    const Limit& limit = life.r.limit;
    Dice dice = life.dice(of_air | 3, 0);
    life.at(s.now + Time(roll(dice, g_talks->again)), EventKind::Air, 0);
    if (life.r.stories.empty())
        return;
    for (size_t i = 0; i < s.companies.size(); ++i)
    {
        const Company& c = s.companies[i];
        bool hurt = false;
        if (c.way == Way::Stays && c.family == none8 && c.place != c.home)
            each_member(s, c, [&](const Index person) { hurt |= s.people[person].wounded(s.now); });
        if (hurt)
            cry(life, Index(i), CallKind::Wounded);
    }

    // The fewer are left, the longer the silence.
    s64 alive = 0, first = 0;
    for (const Population& population : s.populations)
        alive += population.alive, first += population.start;
    const s64 left = first ? std::clamp<s64>(alive * whole / first, g_talks->fewest_left, whole) : whole;
    const auto after = [&](const Time pause, const s32 spread) {
        return s.now + std::max<Time>(Time(part(pause * whole / left, whole + dice.between(-spread, spread))), minute);
    };
    if (s.now >= s.air.story && begin_uncaused(life))
        s.air.story = after(limit.air_story, g_talks->story_spread);
    else if (s.now >= s.air.matter &&
        (dice.chance(g_talks->needs_first) ? need(life) || matter(life) : matter(life) || need(life)))
        s.air.matter = after(limit.air_pause, g_talks->matter_spread);
}

void follow(Life& life)
{
    State& s = life.s;
    if (s.air.seen + 1 >= s.next_entry)
        return;
    const u32 last = s.next_entry - 1; // what is written because of these comes next time
    bool any_urgent = false;
    for (const Story& story : life.r.stories)
        any_urgent |= story.urgent && story.on;
    for (auto it = std::ranges::upper_bound(s.journal, s.air.seen, {}, &Entry::number); it != s.journal.end();
         it = std::ranges::upper_bound(s.journal, s.air.seen, {}, &Entry::number))
    {
        if (it->number > last)
            break;
        const Entry entry = *it;
        s.air.seen = entry.number;
        if (!s.talks.empty())
            settle_calls(life, entry);
        if (!any_urgent || since(s.now, entry.time) > g_talks->urgent_within)
            continue;
        for (size_t row = 0; row < life.r.stories.size(); ++row)
        {
            const Story& story = life.r.stories[row];
            if (!story.urgent || story.on != u8(entry.kind) || !rested(life, Index(row)))
                continue;
            // Whoever was there.
            const std::span<const Term> terms = terms_of(life, story.first_term, story.terms);
            Dice dice = life.dice(of_air | 4, entry.number);
            xr_vector<Index> there = writers(life, true);
            std::erase_if(there, [&](const Index i) { return part_in(s, i, entry.number) > u32(Part::Saw); });
            Talk talk;
            talk.key = s.air.next_talk;
            talk.entry = entry.number;
            talk.cast[2] = doer_of(entry);
            talk.cast[3] = victim_of(entry);
            if (time_for(life, talk, terms) && choose(life, talk, there, terms, {}, 0, dice) != none &&
                begin(life, Index(row), entry.number, talk.cast[0]))
                break;
        }
    }
    s.air.seen = std::max(s.air.seen, last);
}

void line(Life& life, const u32 key)
{
    State& s = life.s;
    const Talk* const talk = keyed(s, key);
    if (!talk || talk->next > s.now)
        return;
    // One that was met was kept for whoever comes late.
    if (talk->row >= life.r.stories.size() || talk->flags & TalkFlags::Done)
        return finish(life, key);
    if (lost_somebody(s, *talk))
        return mourn(life, key);
    if (stays_open(*talk))
        return call_on(life, key);
    next_line(life, key);
}

void arrived(Life& life, const Index company)
{
    State& s = life.s;
    if (company >= s.companies.size())
        return;
    const u32 key = s.companies[company].purpose;
    const Talk* const talk = keyed(s, key);
    // (Whoever goes to see a friend comes without a call.)
    if (!talk || talk->helper != s.companies[company].key || !(talk->flags & TalkFlags::Coming))
        return;
    const Index caller = s.person(talk->cast[0]), leader = companies::leader(s, s.companies[company]);
    const Index theirs = caller == none ? none : s.people[caller].company;
    if (caller == none)
    {
        say_turn(life, key, Turns::Dead);
        return finish(life, key);
    }
    if (leader == none || theirs >= s.companies.size() || s.companies[theirs].place != s.companies[company].place)
        return finish(life, key);
    const Serial by = s.people[leader].serial;
    const CallKind call = talk->call;
    const s32 amount = talk->amount;
    const u32 about = talk->about;
    switch (call)
    {
    case CallKind::Wounded:
        if (treat(life, theirs))
            if (const u32 dressings = carried(s.pasts[leader], Load::Dressings))
                carry(s.pasts[leader], Load::Dressings, dressings - 1);
        break;
    case CallKind::Goods:
    {
        const u32 has = pieces(s.pasts[leader], about);
        hand_over(s, leader, caller, load_of(about),
            std::min(has > g_talks->few ? has - g_talks->few : 0, g_talks->given_most) * piece_of(about));
        break;
    }
    case CallKind::Sale:
        pay(life, leader, caller, amount);
        hand_over(s, caller, leader, load_of(about), for_sale(s.pasts[caller], about));
        break;
    case CallKind::Comrades:
        if (!((s.companies[company].flags | s.companies[theirs].flags) &
                (Flags::Online | Flags::Held | Flags::Protected)))
            companies::merge(life, company, theirs);
        break;
    case CallKind::Attacked:
        for (const Fight& fight : s.fights)
            for (u32 side = 0; side < 2; ++side)
                if (std::ranges::find(fight.sides[side], theirs) != std::end(fight.sides[side]))
                {
                    fights::join(life, fight.key, company, side);
                    return met(life, key, by);
                }
        break;
    case CallKind::Escort:
    {
        // Home, both of them.
        const Index home = s.companies[theirs].home;
        const u8 outing = life.r.outing(OutingKind::Answer);
        if (home == none || home == s.companies[theirs].place || outing == none8)
            break;
        Talk* const goes = keyed(s, key);
        goes->flags = u16((goes->flags & ~TalkFlags::Coming) | TalkFlags::Together);
        goes->until = s.now + measures(life).call_most;
        release(s);
        companies::follow(life, company, theirs);
        companies::go_home(life, theirs);
        return;
    }
    default: break;
    }
    met(life, key, by);
}

bool awaited(const Life& life, const Index company)
{
    const State& s = life.s;
    if (company >= s.companies.size() || !(s.companies[company].flags & Flags::Awaits))
        return false;
    return std::ranges::any_of(s.talks, [&](const Talk& talk) {
        return talk.call != CallKind::None && !(talk.flags & (TalkFlags::Done | TalkFlags::Together)) &&
            s.now < talk.until + (talk.flags & TalkFlags::Coming ? measures(life).call_least : 0) &&
            company_of(s, talk.cast[0]) == company;
    });
}

bool own(const State& s, const u32 offer)
{
    return std::ranges::any_of(
        s.talks, [offer](const Talk& talk) { return talk.need == offer && talk.flags & TalkFlags::Own; });
}

void taken(Life& life, const fact::Offered& fact)
{
    State& s = life.s;
    const auto it = std::ranges::find(s.talks, fact.key, &Talk::need);
    if (!fact.key || it == s.talks.end() || it->flags & TalkFlags::Done)
        return;
    const u32 key = it->key;
    if (fact.done && it->flags & TalkFlags::Own)
        met(life, key, the_player);
    else if (fact.done)
    {
        // The deed and the tie are the journal's; here is only the word of it, and what was promised.
        it->flags = TalkFlags::Done;
        it->cast[1] = the_player;
        if (const Index giver = s.person(it->cast[0]); giver != none)
            people::earn(life, giver, -it->amount);
        say_turn(life, key, Turns::Stranger);
        finish(life, key);
    }
    else if (fact.over)
        finish(life, key);
    else if (fact.taken && !(it->flags & TalkFlags::Coming))
    {
        it->flags = u16((it->flags & ~TalkFlags::Asks) | TalkFlags::Taken);
        it->until = never;
        // He who asked to be seen home sets out with him.
        if (it->call == CallKind::Escort && it->flags & TalkFlags::Own)
        {
            const Index company = company_of(s, it->cast[0]);
            if (company != none)
            {
                s.companies[company].flags &= u16(~Flags::Awaits);
                companies::go_home(life, company);
            }
        }
    }
    else if (!fact.taken && it->flags & TalkFlags::Taken)
        it->until = s.now; // given back: from its next hour on others may come
}

void answered(Life& life, const fact::Answer& fact)
{
    State& s = life.s;
    Talk* const talk = keyed(s, fact.talk);
    if (!talk || talk->call == CallKind::None)
        return;
    const Index caller = s.person(talk->cast[0]);
    if (talk->flags & TalkFlags::Done)
    {
        // He has come for his pay.
        if (talk->flags & TalkFlags::Owes && fact.met && caller != none)
            people::earn(life, caller, -fact.money);
        talk->flags = u16(talk->flags & ~TalkFlags::Owes);
        return;
    }
    if (!fact.met)
    {
        // Whoever else is on his way comes too; nobody new sets out.
        if (!(talk->flags & TalkFlags::Coming))
            talk->flags = u16((talk->flags & ~TalkFlags::Asks) | TalkFlags::Taken);
        talk->until = std::max(talk->until, s.now + measures(life).call_least * g_talks->taken_waits);
        return;
    }
    talk->amount = fact.money;
    if (talk->call == CallKind::Wounded && caller != none && s.people[caller].company < s.companies.size())
        treat(life, s.people[caller].company);
    met(life, fact.talk, the_player);
}

void happened(Life& life, const fact::Happened& fact)
{
    const State& s = life.s;
    const auto name = std::ranges::find(life.r.events, fact.event);
    if (name == life.r.events.end())
        return;
    const u16 event = u16(name - life.r.events.begin() + 1);
    const Index who = fact.who == nobody ? none : s.person(fact.who);
    if (fact.who != nobody && who == none)
        return;
    const bool tired = fact.who != nobody && wrote_lately(life, fact.who);
    xr_vector<Index> rows;
    xr_vector<s32> weights;
    for (size_t row = 0; row < life.r.stories.size(); ++row)
    {
        const Story& story = life.r.stories[row];
        if (story.event != event || !rested(life, Index(row)) || (tired && !story.urgent) ||
            (who != none && !can_write(life, who, story.urgent)))
            continue;
        rows.push_back(Index(row));
        weights.push_back(fresh(life, Index(row)));
    }
    Dice dice = life.dice(of_air | 7, event);
    for (u32 drawn = dice.among(weights); drawn < rows.size(); drawn = dice.among(weights))
    {
        weights[drawn] = 0;
        if (begin(life, rows[drawn], 0, fact.who, 0, &fact))
            return;
    }
}

void studied(Life& life, const Index company)
{
    State& s = life.s;
    if (company >= s.companies.size())
        return;
    const Company& c = s.companies[company];
    const Index leader = companies::leader(s, c);
    if (leader == none)
        return;
    // What the instruments say of the next emission, when anybody can know it.
    s32 hours = 0;
    for (size_t i = 0; i < s.hazards.size() && i < life.r.hazards.size(); ++i)
        if (life.r.hazards[i].emission && s.hazards[i].hour != never && s.hazards[i].hour > s.now)
            hours = s32((s.hazards[i].hour - s.now) / hour) + 1;
    journal::write(life, {.kind = EntryKind::Studied, .weight = g_weights->studied, .place = c.place,
        .vertex = c.vertex, .who = s.people[leader].serial, .about = c.community, .flags = EntryFlags::Community,
        .amount = hours});
}
} // namespace life::air
