// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "Systems.h"

// Two companies come upon each other (LIFE.md, 9): on a stretch, at a point of a way, at a place. What the frame and
// the kind of the pair admit is weighed here; near the player the core only says what is to be performed, and the game
// does the rest.
namespace life::meetings
{
namespace
{
// configs\engine\life_meetings.ltx
struct Meetings
{
    u32 gives_from;
    s32 together, together_by_company, demands_by_greed, demands_part, pays, pays_part, pays_by_courage, pays_least,
        shoots, shoots_part, shoots_by_courage, ordered_odds, tension_part, odds_part, odds_most, by_courage,
        ordered, personal, warned, in_care, turns, turns_by_courage, prey_odds, prey_chance, pack_at_home,
        pack_outside, alone_in_its_hours, alone, hungry, crowd_part, courage_part, band_large, band, hunters_odds,
        bands_to_shoot, people_shoot, people_shoot_part, people_shoot_by_courage, people_shoot_most, joins,
        joins_by_courage, joins_least;
    u8 crowd;

    void Read(const Tuning::Section& in)
    {
        in(gives_from, "gives_from", 1);
        in(together, "together");
        in(together_by_company, "together_by_company");
        in(demands_by_greed, "demands_by_greed");
        in(demands_part, "demands_part", 1);
        in(pays, "pays");
        in(pays_part, "pays_part", 1);
        in(pays_by_courage, "pays_by_courage");
        in(pays_least, "pays_least", 0, 1000);
        in(shoots, "shoots");
        in(shoots_part, "shoots_part", 1);
        in(shoots_by_courage, "shoots_by_courage");
        in(ordered_odds, "ordered_odds", 0);
        in(tension_part, "tension_part", 1);
        in(odds_part, "odds_part", 1);
        in(odds_most, "odds_most");
        in(by_courage, "by_courage");
        in(ordered, "ordered");
        in(personal, "personal");
        in(warned, "warned");
        in(in_care, "in_care");
        in(turns, "turns");
        in(turns_by_courage, "turns_by_courage");
        in(prey_odds, "prey_odds", 0);
        in(prey_chance, "prey_chance", 0, 1000);
        in(pack_at_home, "pack_at_home");
        in(pack_outside, "pack_outside");
        in(alone_in_its_hours, "alone_in_its_hours");
        in(alone, "alone");
        in(hungry, "hungry");
        in(crowd, "crowd");
        in(crowd_part, "crowd_part", 1);
        in(courage_part, "courage_part", 1);
        in(band_large, "band_large", 0);
        in(band, "band", 0);
        in(hunters_odds, "hunters_odds", 0);
        in(bands_to_shoot, "bands_to_shoot", 0, 1000);
        in(people_shoot, "people_shoot");
        in(people_shoot_part, "people_shoot_part", 1);
        in(people_shoot_by_courage, "people_shoot_by_courage");
        in(people_shoot_most, "people_shoot_most", 0, 1000);
        in(joins, "joins");
        in(joins_by_courage, "joins_by_courage");
        in(joins_least, "joins_least", 0, 1000);
    }
};
const Tuning::Table<Meetings> g_meetings{"engine_life_meetings"};

[[nodiscard]] const MeetingMeasures& measures(const Life& life) { return life.r.measures.meetings; }

// ---- who they are ---------------------------------------------------------------------------------------------------

bool goes_with(const Company& a, const Index of_b, const Company& b)
{
    return a.flags & Flags::Led && (a.with == of_b || (b.flags & Flags::Led && a.with == b.with));
}

// A script leads it, or no cause of the simulation may kill in it: nobody falls upon it and it falls upon nobody.
bool set_apart(const Company& company)
{
    return company.flags & (Flags::Held | Flags::Protected | Flags::Player | Flags::Captive);
}

bool speaks(const Life& life, const Company& company)
{
    return company.family == none8 && company.community < life.communities() &&
        life.r.communities[company.community].speaks;
}

bool sent_to(const Life& life, const Company& company, const OutingKind kind)
{
    return company.outing < life.r.outings.size() && life.r.outings[company.outing].kind == kind;
}

// Of a company that stays; 0 when it has no end, or none yet.
Time stays_until(const Company& company)
{
    return company.way == Way::Stays && company.until != never ? company.until : 0;
}

// Sent to take or to rob this very place.
bool storms(const Life& life, const Company& company, const Index place)
{
    return place != none && company.purpose == place && sent_to(life, company, OutingKind::Raid);
}

s32 temper(const Life& life, const Company& company, const Trait trait)
{
    if (company.family < life.families())
        return trait == Trait::Courage ? life.r.families[company.family].courage / 10 : 0;
    const Index lead = companies::leader(life.s, company);
    return lead == none ? 0 : people::trait(life.s.people[lead], trait);
}

Serial speaker(const State& s, const Company& company)
{
    const Index lead = companies::leader(s, company);
    return lead == none ? nobody : s.people[lead].serial;
}

s32 odds(const Life& life, const Company& a, const Company& b)
{
    return ratio(companies::strength(life, a), std::max(companies::strength(life, b), 1));
}

// Against all who would stand by them where they stay.
s32 odds_there(const Life& life, const Company& a, const Company& b)
{
    s64 against = std::max(companies::strength(life, b), 1);
    if (b.place != none && b.family == none8)
        places::each_at(life.s, life.m, b.place, [&](Index, const Company& other) {
            if (other.key != b.key && other.family == none8 && other.community == b.community && !set_apart(other))
                against += companies::strength(life, other);
        });
    return ratio(companies::strength(life, a), against);
}

// Somebody of `a` has such a tie to somebody of `b`.
bool bound(const Life& life, const Company& a, const Index of_b, const TieKind kind, const s32 least)
{
    const State& s = life.s;
    for (Index i = a.first; i != none; i = s.people[i].next)
        for (const Tie& known : s.pasts[i].ties)
        {
            if (known.who == nobody || known.kind != kind || std::abs(s32(known.value)) < least)
                continue;
            if (const Index other = s.person(known.who); other != none && s.people[other].company == of_b)
                return true;
        }
    return false;
}

bool spares(const Life& life, const Company& a, const Index of_b)
{
    return bound(life, a, of_b, TieKind::Saviour, measures(life).owes) ||
        bound(life, a, of_b, TieKind::Friend, measures(life).likes);
}

bool looks_for(const Life& life, const Company& a, const Index of_b)
{
    const State& s = life.s;
    return std::ranges::any_of(s.pursuits, [&](const Pursuit& pursuit) {
        if (pursuit.company != a.key || pursuit.until <= s.now)
            return false;
        const Index whom = s.person(pursuit.whom);
        return whom != none && s.people[whom].company == of_b;
    });
}

// ---- a word ---------------------------------------------------------------------------------------------------------

// What the one knows of roads and places the other knows from now on, and the people hear what is new to them.
void tell_each_other(Life& life, const Index a, const Index b)
{
    State& s = life.s;
    constexpr size_t most = sizeof(Known::entries) / sizeof(u32);
    std::array<u32, 2 * most> both{};
    std::ranges::copy(s.known[a].entries, both.begin());
    std::ranges::copy(s.known[b].entries, both.begin() + most);
    std::ranges::sort(both, std::greater{});
    Known now_known;
    size_t count = 0;
    for (size_t i = 0; i < both.size() && count < most; ++i)
        if (both[i] && (!i || both[i] != both[i - 1]) && s.entry(both[i]))
            now_known.entries[count++] = both[i];
    for (const Index company : {a, b})
    {
        const Known before = std::exchange(s.known[company], now_known);
        for (const u32 number : now_known.entries)
        {
            if (!number || std::ranges::find(before.entries, number) != std::end(before.entries))
                continue;
            const Entry heard = *s.entry(number);
            xr_vector<Serial> listeners;
            for (Index i = s.companies[company].first; i != none; i = s.people[i].next)
                listeners.push_back(s.people[i].serial);
            for (const Serial listener : listeners)
                if (const Index i = s.person(listener); i != none)
                    people::hear(life, i, heard, Part::Told);
        }
    }
}

Index with_most(const State& s, const Company& company, const Load load, const u32 least)
{
    Index best = none;
    u32 most = least;
    for (Index i = company.first; i != none; i = s.people[i].next)
        if (const u32 count = carried(s.pasts[i], load); count >= most)
            best = i, most = count + 1;
    return best;
}

Index without_any(const State& s, const Company& company, const Load load)
{
    for (Index i = company.first; i != none; i = s.people[i].next)
        if (!carried(s.pasts[i], load))
            return i;
    return none;
}

// Whoever has enough gives one to whoever has none: among his own for nothing, to others for what it costs.
void barter(Life& life, const Index from, const Index to)
{
    State& s = life.s;
    constexpr std::pair<Load, u32> shared[]{{Load::Meals, Goods::Meals}, {Load::Dressings, Goods::Dressings}};
    for (const auto& [load, good] : shared)
    {
        const Index gives = with_most(s, s.companies[from], load, g_meetings->gives_from);
        const Index takes = without_any(s, s.companies[to], load);
        if (gives == none || takes == none || s.people[takes].community >= life.communities() ||
            !life.r.communities[s.people[takes].community].needs)
            continue;
        const bool own = s.companies[from].community == s.companies[to].community;
        const s32 price = own || good >= life.r.goods.size() ? 0 : life.r.goods[good].price;
        if (s64(s.people[takes].purse) < price)
            continue;
        carry(s.pasts[gives], load, carried(s.pasts[gives], load) - 1);
        carry(s.pasts[takes], load, 1);
        if (price > 0)
        {
            people::earn(life, takes, -price);
            people::earn(life, gives, price);
        }
        else
            people::tie(life, takes, s.people[gives].serial, TieKind::Friend, g_ties->gave);
    }
}

Index untreated(const Life& life, const Company& company)
{
    const State& s = life.s;
    for (Index i = company.first; i != none; i = s.people[i].next)
        if (s.people[i].well > s.now + life.r.limit.wound_treated)
            return i;
    return none;
}

void treat(Life& life, const Index helpers, const Index others, const Index place, const Index vertex)
{
    State& s = life.s;
    const Index hurt = untreated(life, s.companies[others]);
    const Index helper = with_most(s, s.companies[helpers], Load::Dressings, 1);
    if (hurt == none || helper == none)
        return;
    carry(s.pasts[helper], Load::Dressings, carried(s.pasts[helper], Load::Dressings) - 1);
    Person& person = s.people[hurt];
    person.well = s.now + life.r.limit.wound_treated;
    life.at(person.well, EventKind::Wound, person.serial);
    const Serial whom = person.serial, who = s.people[helper].serial;
    // (What he owes from now on follows from the entry.)
    journal::write(life, {.kind = EntryKind::Saved, .cause = Cause::Person, .weight = g_weights->cared_for,
        .place = place, .vertex = vertex, .who = who, .whom = whom, .flags = EntryFlags::Seen});
}

// Two of one kind with one goal go on together; the higher leads.
bool gather(Life& life, const Index a, const Index b)
{
    const State& s = life.s;
    const Company &x = s.companies[a], &y = s.companies[b];
    const auto alone = [&](const Company& company, const Index of) {
        constexpr u16 busy = Flags::Held | Flags::Foreign | Flags::Online | Flags::Led | Flags::Home;
        return company.way == Way::Walks && !(company.flags & busy) && company.outing != none8 &&
            std::ranges::none_of(s.companies, [&](const Company& other) {
                return other.way != Way::Gone && other.flags & Flags::Led && other.with == of;
            });
    };
    if (x.community != y.community || x.goal != y.goal || x.goal == none || x.outing != y.outing || !alone(x, a) ||
        !alone(y, b))
        return false;
    const s32 liked = g_meetings->together +
        g_meetings->together_by_company * (temper(life, x, Trait::Company) + temper(life, y, Trait::Company));
    const bool first = std::tuple(x.step, x.count, y.key) >= std::tuple(y.step, y.count, x.key);
    const Index leads = first ? a : b, goes = first ? b : a;
    if (!life.dice(life.s.companies[goes]).chance(liked))
        return false;
    companies::follow(life, goes, leads);
    return true;
}

void friends(Life& life, const Index a, const Index b, const Index place, const Index vertex)
{
    State& s = life.s;
    const Company &x = s.companies[a], &y = s.companies[b];
    if (!speaks(life, x) || !speaks(life, y))
        return;
    if ((x.flags | y.flags) & Flags::Online)
    {
        if (y.object == 0xffff || x.object == 0xffff)
            return;
        const bool helps = untreated(life, y) != none || untreated(life, x) != none;
        const bool guest = place != none && y.home == place;
        const Time until = std::max(guest && !helps ? stays_until(x) : 0, s.now + measures(life).a_word);
        using intent::Act;
        life.intend(a, intent::Perform{helps ? Act::Treat : guest ? Act::Guest : Act::Greet, y.object, until, place});
        return;
    }
    // At a place the board and the counter are there for the first two.
    if (place == none)
    {
        tell_each_other(life, a, b);
        barter(life, a, b);
        barter(life, b, a);
    }
    treat(life, a, b, place, vertex);
    treat(life, b, a, place, vertex);
    if (place == none)
        gather(life, a, b);
}

// ---- a demand -------------------------------------------------------------------------------------------------------

bool robs(const Life& life, const Company& a, const Company& b)
{
    const u8 toll = life.r.outing(OutingKind::Toll);
    return toll != none8 && a.community < life.communities() &&
        life.r.communities[a.community].acts[toll] != May::Never && frame::pair(life, a, b) == PairKind::Prey;
}

u32 share_asked(const Life& life, const Person& person)
{
    const u8 toll = life.r.outing(OutingKind::Toll);
    const s32 fee = toll == none8 ? 0 : life.r.outings[toll].pay;
    return fee > 0 ? std::min(person.purse, u32(fee)) : u32(std::max(part(person.purse, life.r.limit.toll), 0));
}

u32 asked_of(const Life& life, const Company& company)
{
    u32 sum = 0;
    for (Index i = company.first; i != none; i = life.s.people[i].next)
        sum += share_asked(life, life.s.people[i]);
    return sum;
}

void pay(Life& life, const Index payers, const Index takers, const Index place, const Index vertex)
{
    State& s = life.s;
    xr_vector<Index> give, take;
    for (Index i = s.companies[payers].first; i != none; i = s.people[i].next)
        give.push_back(i);
    for (Index i = s.companies[takers].first; i != none; i = s.people[i].next)
        take.push_back(i);
    if (take.empty())
        return;
    const Serial who = speaker(s, s.companies[payers]), whom = speaker(s, s.companies[takers]);
    const u8 community = s.companies[takers].community;
    u32 sum = 0;
    for (const Index i : give)
        if (const u32 amount = share_asked(life, s.people[i]))
        {
            sum += amount;
            people::earn(life, i, -s32(amount));
        }
    const u32 count = u32(take.size());
    for (u32 i = 0; i < count; ++i)
        if (const u32 amount = sum / count + (i ? 0 : sum % count))
            people::earn(life, take[i], s32(amount));
    journal::write(life, {.kind = EntryKind::PaidToll, .cause = Cause::Person, .weight = g_weights->toll_paid,
        .place = place, .vertex = vertex, .who = who, .whom = whom, .about = community,
        .flags = EntryFlags::Community | EntryFlags::Seen, .amount = s32(sum)});
}

bool demands(const Life& life, const Index robber, const Index victim)
{
    const State& s = life.s;
    const Company &x = s.companies[robber], &y = s.companies[victim];
    return robs(life, x, y) && !(x.flags & (Flags::Hides | Flags::Stranger | Flags::Led)) && x.afraid <= s.now &&
        fights::standing(life, x) && !frame::respects(life, x, y) && !spares(life, x, victim) &&
        odds_there(life, x, y) >= (sent_to(life, x, OutingKind::Toll) ? whole : life.r.limit.clearly);
}

// The robber speaks before he shoots. True when that settled it, one way or the other.
bool demand(Life& life, const Index robber, const Index victim, const Index place, const Index vertex)
{
    if (!demands(life, robber, victim))
        return false;
    State& s = life.s;
    const Company &x = s.companies[robber], &y = s.companies[victim];
    const s32 stronger = odds_there(life, x, y), clearly = life.r.limit.clearly;
    Dice his = life.dice(s.companies[robber]);
    const Meetings& m = *g_meetings;
    const s32 wants = life.r.limit.demand + m.demands_by_greed * temper(life, x, Trait::Greed) +
        (stronger - clearly) / m.demands_part;
    if (!sent_to(life, x, OutingKind::Toll) && !his.chance(std::clamp(wants, 0, measures(life).surest)))
        return false;

    const u32 asked = asked_of(life, y);
    if (!asked && !y.loads)
        return true; // nothing to be had
    const bool gives_in = stronger >= measures(life).hopeless;
    const s32 courage = temper(life, y, Trait::Courage);
    if (y.loads)
    {
        // He came for the load, not for a fee.
        if (!gives_in)
        {
            fights::begin(life, robber, victim, place, vertex, Cause::Person);
            return true;
        }
        goods::rob(life, robber, victim);
        take(life, robber, victim);
    }
    else
    {
        const bool would = y.community < life.communities() && life.r.communities[y.community].pays_toll;
        Dice theirs = life.dice(s.companies[victim]);
        const s32 pays = m.pays + (stronger - whole) / m.pays_part - m.pays_by_courage * courage;
        if (would && theirs.chance(std::clamp(pays, m.pays_least, measures(life).surest)))
            pay(life, victim, robber, place, vertex);
        else if (gives_in && would)
        {
            goods::rob(life, robber, victim);
            take(life, robber, victim);
        }
        else
        {
            const s32 shoots = m.shoots + (stronger - clearly) / m.shoots_part +
                m.shoots_by_courage * temper(life, x, Trait::Courage);
            if (stronger >= clearly && his.chance(std::clamp(shoots, 0, measures(life).surest)))
                fights::begin(life, robber, victim, place, vertex, Cause::Person);
            return true;
        }
    }
    make_truce(life, robber, victim, s.now + life.r.limit.paid);
    return true;
}

// ---- enemies --------------------------------------------------------------------------------------------------------

// All who come to storm a place against all who hold it: the first of them does not wait for the last.
s32 odds_of_storm(const Life& life, const Company& first)
{
    s64 stormed_by = 0, held_by = 0;
    for (const Company& c : life.s.companies)
    {
        if (c.way == Way::Gone || c.family != none8 || set_apart(c))
            continue;
        const bool enemy = frame::hostile(life, first, c);
        if (!enemy && storms(life, c, first.place) && (c.place == first.place || c.goal == first.place))
            stormed_by += companies::strength(life, c);
        else if (enemy && c.place == first.place && c.way != Way::Walks)
            held_by += companies::strength(life, c);
    }
    return ratio(stormed_by, std::max<s64>(held_by, 1));
}

// How likely `a` falls upon `b`, thousandths.
s32 will(const Life& life, const Index a, const Index b, const s32 base, const bool at_gate)
{
    const State& s = life.s;
    const Company &x = s.companies[a], &y = s.companies[b];
    if (set_apart(x) || set_apart(y) || x.flags & (Flags::Hides | Flags::Stranger | Flags::Led) || x.afraid > s.now ||
        x.community >= life.communities() || !fights::standing(life, x) || !fights::standing(life, y))
        return 0;
    if (frame::respects(life, x, y) || spares(life, x, b))
        return 0;
    const Community& who = life.r.communities[x.community];
    const bool ordered = sent_to(life, x, OutingKind::Raid);
    const bool personal = looks_for(life, x, b) || bound(life, x, b, TieKind::Foe, measures(life).hates);
    const Meetings& m = *g_meetings;
    const s32 needed = who.breaks_at > whole ? 0 : ordered ? m.ordered_odds : personal ? whole : life.r.limit.clearly;
    const bool storm = ordered && storms(life, x, x.place);
    const s32 stronger = storm ? odds_of_storm(life, x) : odds_there(life, x, y);
    if (stronger < needed)
        return 0;
    if (storm)
        return whole;
    s32 chance = base + factions::tension(life, x.community, y.community) / m.tension_part +
        std::min((stronger - std::max(needed, whole)) / m.odds_part, m.odds_most) +
        m.by_courage * temper(life, x, Trait::Courage) / 2;
    if (ordered)
        chance += m.ordered;
    if (personal)
        chance += m.personal;
    if (at_gate && who.warns && y.afraid > s.now)
        chance += m.warned;
    if (sent_to(life, x, OutingKind::Caravan) || sent_to(life, x, OutingKind::Guide))
        chance += m.in_care;
    return std::clamp(chance, 0, measures(life).surest);
}

bool sees(Life& life, const Index a, const Index b)
{
    State& s = life.s;
    const Company& y = s.companies[b];
    const bool lamp = y.community < life.communities() && life.r.communities[y.community].lamps;
    const MeetingMeasures& m = measures(life);
    const s32 chance = !m.night(s.now) ? m.seen_by_day : m.seen_by_night + (lamp ? m.seen_by_its_lamp : 0);
    return life.dice(s.companies[a]).chance(chance + m.seen_for_each * y.count);
}

bool holds(const Life& life, const Company& company, const Index place)
{
    return company.home == place || (company.family == none8 && life.s.places[place].owner == company.community);
}

// Two who will not fight and cannot stay: the guest leaves, of two guests the weaker.
void one_leaves(Life& life, const Index a, const Index b, const Index place)
{
    const Company &x = life.s.companies[a], &y = life.s.companies[b];
    const bool first_holds = holds(life, x, place), second_holds = holds(life, y, place);
    const bool first_goes = first_holds == second_holds ? odds(life, x, y) < whole : second_holds;
    const Index goes = first_goes ? a : b, other = first_goes ? b : a;
    const auto can = [&](const Index of) {
        constexpr u16 rooted = Flags::Held | Flags::Foreign | Flags::Resident | Flags::Player;
        return life.s.companies[of].way == Way::Stays && !(life.s.companies[of].flags & rooted);
    };
    const Index away = can(goes) ? goes : can(other) ? other : none;
    if (away == none)
        return;
    life.s.companies[away].afraid = life.s.now + measures(life).wary;
    fights::flee(life, away);
}

// Whoever is asked to turn round on the road and has no order to go on does.
void turned_away(Life& life, const Index a, const Index b)
{
    State& s = life.s;
    const s32 stronger = odds(life, s.companies[a], s.companies[b]);
    if (stronger < life.r.limit.clearly && stronger > ratio(whole, life.r.limit.clearly))
        return;
    const Index weaker = stronger < whole ? a : b, other = stronger < whole ? b : a;
    Company& c = s.companies[weaker];
    if (!speaks(life, s.companies[other]) || c.way != Way::Walks || set_apart(c) ||
        c.flags & (Flags::Foreign | Flags::Home | Flags::Led | Flags::Stranger) ||
        c.urgency <= Urgency::Rota || c.home == none || !life.dice(c).chance(
            g_meetings->turns - g_meetings->turns_by_courage * temper(life, c, Trait::Courage)))
        return;
    c.afraid = s.now + measures(life).wary;
    companies::go_home(life, weaker);
}

// At a neutral place, or on the road that leads through one.
[[nodiscard]] bool neutral(const Life& life, const Index place, const Index vertex)
{
    if (place != none)
        return life.m.places[place].kinds & Kinds::Neutral;
    if (vertex >= life.m.vertices.size() || life.m.vertices[vertex].level >= life.m.levels.size())
        return false;
    const Level& level = life.m.levels[life.m.vertices[vertex].level];
    return std::ranges::any_of(std::span(life.m.places).subspan(level.first_place, level.places),
        [vertex](const Place& there) { return there.vertex == vertex && there.kinds & Kinds::Neutral; });
}

// What holds enemies apart: an emission over one shelter, neutral ground, a treaty of their councils. 0: nothing.
Time peace(const Life& life, const Company& a, const Company& b, const Index place, const Index vertex)
{
    const State& s = life.s;
    const Index level = vertex < life.m.vertices.size() ? life.m.vertices[vertex].level : none;
    Time until = 0;
    if (place != none)
    {
        const u16 kinds = life.m.places[place].kinds;
        if (hazards::raging(life, level) && kinds & (Kinds::Shelter | Kinds::Underground))
            until = hazards::over(life, level) + measures(life).to_part;
    }
    if (neutral(life, place, vertex))
        until = std::max({until, stays_until(a), stays_until(b), s.now + measures(life).to_part});
    if (factions::truce(life, a.community, b.community))
        until = std::max({until, stays_until(a), stays_until(b), s.now + measures(life).in_passing});
    return until;
}

void foes(Life& life, const Index a, const Index b, const Index place, const Index vertex)
{
    State& s = life.s;
    const Company &x = s.companies[a], &y = s.companies[b];
    const Index level = vertex < life.m.vertices.size() ? life.m.vertices[vertex].level : none;
    const bool blood = frame::pair(life, x, y) == PairKind::Blood || frame::pair(life, y, x) == PairKind::Blood;
    if (!blood)
    {
        if (const Time until = peace(life, x, y, place, vertex))
        {
            make_truce(life, a, b, until);
            return;
        }
        if (level != none && hazards::raging(life, level))
            return; // everybody runs
    }
    if (set_apart(x) || set_apart(y))
        return;
    if ((x.flags | y.flags) & Flags::Online)
    {
        if (storms(life, x, place))
            fights::begin(life, a, b, place, vertex, Cause::Person);
        else if (!blood)
            for (const auto& [robber, victim] : {std::pair{a, b}, std::pair{b, a}})
            {
                const Company& pays = s.companies[victim];
                if (s.companies[robber].object == 0xffff || pays.object == 0xffff || !demands(life, robber, victim))
                    continue;
                life.intend(robber,
                    intent::Perform{intent::Act::Toll, pays.object, s.now + measures(life).a_word, place,
                        s32(asked_of(life, pays))});
                break;
            }
        return;
    }
    if (place == none && !sees(life, a, b))
        return;
    if (!blood && (demand(life, a, b, place, vertex) || demand(life, b, a, place, vertex)))
        return;

    const auto eager = [&](const Index who, const Index whom, const bool at_gate) {
        // Whoever could have robbed does not kill for nothing, unless he was sent to or looks for this very man.
        const Company &c = s.companies[who], &other = s.companies[whom];
        if (!blood && robs(life, c, other) && !sent_to(life, c, OutingKind::Raid) && !looks_for(life, c, whom))
            return 0;
        return will(life, who, whom, blood ? life.r.limit.attack_blood : life.r.limit.attack_war, at_gate);
    };
    const s32 first = eager(a, b, false), second = eager(b, a, place != none && holds(life, y, place));
    if (first && life.dice(s.companies[a]).chance(first))
        fights::begin(life, a, b, place, vertex, Cause::Person);
    else if (second && life.dice(s.companies[b]).chance(second))
        fights::begin(life, b, a, place, vertex, Cause::Person);
    else if (place != none)
        one_leaves(life, a, b, place);
    else if (!blood)
        turned_away(life, a, b);
}

// ---- beasts ---------------------------------------------------------------------------------------------------------

s32 hunger(const Life& life, const Company& pack) // whole: it wants to eat
{
    return ratio(since(life.s.now, pack.hungry), std::max<Time>(life.r.families[pack.family].hungry_after, 1));
}

void two_packs(Life& life, const Index a, const Index b, const Index place, const Index vertex)
{
    State& s = life.s;
    for (const auto& [hunter, prey] : {std::pair{a, b}, std::pair{b, a}})
    {
        const Company &x = s.companies[hunter], &y = s.companies[prey];
        const Family& family = life.r.families[x.family];
        if (x.family == y.family || !(family.eats >> y.family & 1) || x.afraid > s.now || hunger(life, x) < whole ||
            odds(life, x, y) < g_meetings->prey_odds ||
            !life.dice(s.companies[hunter]).chance(g_meetings->prey_chance))
            continue;
        fights::begin(life, hunter, prey, place, vertex, Cause::Beast);
        return;
    }
}

// How likely a pack falls upon people. A crowd is avoided, whoever goes alone at night is not.
s32 hunts(const Life& life, const Index pack, const Index folk, const Index place, const s32 band)
{
    const State& s = life.s;
    const Company &x = s.companies[pack], &y = s.companies[folk];
    const Family& family = life.r.families[x.family];
    const s32 stronger = odds_there(life, x, y), wants = hunger(life, x);
    const bool ground = family.holds_ground || (place != none && x.home == place);
    const bool starves = beasts::starves(life, x, s.now);
    if (x.afraid > s.now || (stronger < whole + band && !starves))
        return 0;
    const bool abroad = beasts::out(life, x, s.now);
    if (!ground && !abroad && !starves)
        return 0;
    const Meetings& m = *g_meetings;
    s32 chance = ground ? m.pack_at_home : m.pack_outside;
    if (family.people && y.count == 1)
        chance += abroad ? m.alone_in_its_hours : m.alone;
    if (wants >= whole)
        chance += m.hungry;
    if (y.count >= m.crowd && !ground)
        chance /= m.crowd_part;
    return std::clamp(part(chance + family.courage / m.courage_part, zone::curve(life, Curves::Boldness)), 0,
        measures(life).surest);
}

void beasts_and_people(Life& life, const Index pack, const Index folk, const Index arrived, const Index place,
    const Index vertex)
{
    State& s = life.s;
    const Company &x = s.companies[pack], &y = s.companies[folk];
    if ((x.flags | y.flags) & Flags::Online || set_apart(x) || set_apart(y) || y.community >= life.communities() ||
        !fights::standing(life, y))
        return;
    const Index level = vertex < life.m.vertices.size() ? life.m.vertices[vertex].level : none;
    if (level != none && hazards::raging(life, level) && !life.r.communities[y.community].spared)
        return;
    if (place == none && !sees(life, arrived, arrived == pack ? folk : pack))
        return;
    // Whatever drives a wave leaves its beasts no choice.
    if (x.hazard != none8 && place != none && arrived == pack)
    {
        fights::begin(life, pack, folk, place, vertex, Cause::Beast);
        return;
    }
    const Meetings& m = *g_meetings;
    const s32 band = life.r.families[x.family].weight >= life.r.measures.beasts.large ? m.band_large : m.band;
    if (life.dice(s.companies[pack]).chance(hunts(life, pack, folk, place, band)))
    {
        fights::begin(life, pack, folk, place, vertex, Cause::Beast);
        return;
    }
    // Hunters came for it; others shoot when it costs them nothing, if their people hunt of their own accord.
    const u8 hunt = life.r.outing(OutingKind::Hunt);
    const s32 stronger = odds(life, y, x);
    const bool came_for_it = sent_to(life, y, OutingKind::Hunt) && place != none && y.goal == place;
    const bool would = !(y.flags & (Flags::Hides | Flags::Led)) && hunt != none8 &&
        life.r.communities[y.community].acts[hunt] == May::Always;
    s32 chance = 0;
    if (came_for_it && stronger >= m.hunters_odds)
        chance = whole;
    else if (would && y.afraid <= s.now && stronger >= whole + m.bands_to_shoot * band)
        chance = std::clamp(m.people_shoot + (stronger - whole) / m.people_shoot_part +
            m.people_shoot_by_courage * temper(life, y, Trait::Courage), 0, m.people_shoot_most);
    if (chance && life.dice(s.companies[folk]).chance(chance))
        fights::begin(life, folk, pack, place, vertex, Cause::Person);
    else if (place != none)
        one_leaves(life, pack, folk, place);
}

// ---- somebody else's fight ------------------------------------------------------------------------------------------

void takes_a_side(Life& life, const Index company, const Index fighting, const Index place)
{
    State& s = life.s;
    const auto fight = std::ranges::find_if(s.fights, [&](const Fight& one) {
        return std::ranges::contains(one.sides[0], fighting) || std::ranges::contains(one.sides[1], fighting);
    });
    const Company& c = s.companies[company];
    if (fight == s.fights.end() || (place == none && fight->place != none) || c.family != none8 ||
        c.community >= life.communities() || c.flags & (Flags::Online | Flags::Hides | Flags::Led) || set_apart(c) ||
        !fights::standing(life, c))
        return;
    for (u32 side = 0; side < 2; ++side)
    {
        bool own = false, against = false, elder = false;
        for (const Index i : fight->sides[side])
            own = own || (i != none && s.companies[i].family == none8 && (s.companies[i].community == c.community ||
                (storms(life, c, place) && storms(life, s.companies[i], place))));
        for (const Index i : fight->sides[1 - side])
        {
            if (i == none)
                continue;
            against = against || frame::hostile(life, c, s.companies[i]);
            elder = elder || (s.companies[i].family == none8 && s.companies[i].step > c.step + 1);
        }
        const bool called = c.goal == fight->place && c.goal != none && c.urgency <= Urgency::Danger;
        // Beginners do not run into a fight of veterans.
        if (!own || !against || (elder && !called))
            continue;
        const s32 brave = std::clamp(g_meetings->joins + g_meetings->joins_by_courage * temper(life, c, Trait::Courage),
            g_meetings->joins_least, measures(life).surest);
        if (called || life.dice(s.companies[company]).chance(brave))
            fights::join(life, fight->key, company, side);
        return;
    }
}

// The one whose turn it is, as long as nothing has become of it: its key, and that it is where it was.
bool as_before(const State& s, const Index company, const u32 key, const u8 generation, const Way way)
{
    const Company& c = s.companies[company];
    return c.key == key && c.generation == generation && c.way == way && !(c.flags & Flags::Led);
}

// The oldest first, whatever rows they have.
void by_key(const State& s, xr_vector<Index>& companies_met)
{
    std::ranges::sort(companies_met, {}, [&](const Index i) { return s.companies[i].key; });
}

// Those that come towards it on the stretch from `at` to `ahead`. Whoever is at the other end is met there.
void towards(const Life& life, const Index company, const Index at, const Index ahead, xr_vector<Index>& met)
{
    const State& s = life.s;
    if (ahead >= s.first_at.size())
        return;
    const u32 length = read::metres(life.m, at, ahead);
    for (Index i = s.first_at[ahead]; i != none; i = s.companies[i].beside)
        if (const Company& other = s.companies[i]; i != company && other.way == Way::Walks && other.to == at &&
            !(other.flags & (Flags::Led | Flags::Camping)) && other.left + roads::travel(life, other, length) > s.now)
            met.push_back(i);
}

// One after another, as long as it stays on its way.
void meet_each(Life& life, const Index company, xr_vector<Index>& met, const Index at)
{
    const State& s = life.s;
    by_key(s, met);
    const u32 key = s.companies[company].key;
    const u8 generation = s.companies[company].generation;
    for (const Index other : met)
    {
        if (!as_before(s, company, key, generation, Way::Walks))
            return;
        if (s.companies[other].way != Way::Gone)
            between(life, company, other, none, at);
    }
}
} // namespace

void on_road(Life& life, const Index company)
{
    State& s = life.s;
    if (company >= s.companies.size())
        return;
    const Company& c = s.companies[company];
    if (c.way != Way::Walks || c.vertex >= s.first_at.size() || c.flags & Flags::Led)
        return;
    const Route& route = s.routes[company];
    const Index at = c.vertex, planned = route.at < route.count ? route.points[route.at] : none;
    const Index ahead = c.to != none && c.to != at ? c.to : planned;
    const auto walks = [&](const Company& who, const u32 metres) { return roads::travel(life, who, metres); };

    xr_vector<Index> met;
    const u32 length = ahead == none ? 0 : read::metres(life.m, at, ahead);
    for (Index i = s.first_at[at]; i != none; i = s.companies[i].beside)
    {
        const Company& other = s.companies[i];
        if (i == company || other.flags & Flags::Led)
            continue;
        const bool here = other.way != Way::Walks || other.flags & Flags::Camping || other.to == none || other.to == at;
        // Ahead of it on the same stretch: it is met when it is overtaken.
        if (here || (other.to == ahead && s.now + walks(c, length) < other.left + walks(other, length)))
            met.push_back(i);
    }
    towards(life, company, at, ahead, met);
    meet_each(life, company, met, at);
}

void head_on(Life& life, const Index company)
{
    const State& s = life.s;
    // (Nobody has come far before the world is composed.)
    if (!s.generation || company >= s.companies.size())
        return;
    const Company& c = s.companies[company];
    if (c.way != Way::Walks || c.to == none || c.to == c.vertex || c.left != s.now ||
        c.flags & (Flags::Led | Flags::Online))
        return;
    xr_vector<Index> met;
    towards(life, company, c.vertex, c.to, met);
    meet_each(life, company, met, c.vertex);
}

void at_place(Life& life, const Index company, const Index place)
{
    State& s = life.s;
    if (company >= s.companies.size() || place >= life.m.places.size())
        return;
    const Company& c = s.companies[company];
    const Index vertex = life.m.places[place].vertex;
    xr_vector<Index> strangers;
    Index host = none;
    places::each_at(s, life.m, place, [&](const Index i, const Company& other) {
        if (i == company || other.flags & Flags::Led)
            return;
        if (other.way == Way::Fights || frame::hostile(life, c, other) || frame::hostile(life, other, c))
            strangers.push_back(i);
        // One of those who are at home greets for all.
        else if (other.family == none8 && (host == none || std::tuple(other.home != place, other.key) <
            std::tuple(s.companies[host].home != place, s.companies[host].key)))
            host = i;
    });
    by_key(s, strangers);

    const u32 key = c.key;
    const u8 generation = c.generation;
    for (const Index other : strangers)
    {
        if (!as_before(s, company, key, generation, Way::Stays))
            return;
        if (s.companies[other].way != Way::Gone && s.companies[other].place == place)
            between(life, company, other, place, vertex);
    }
    if (host != none && as_before(s, company, key, generation, Way::Stays) && s.companies[host].way == Way::Stays)
        between(life, company, host, place, vertex);
}

void between(Life& life, const Index a, const Index b, const Index place, const Index vertex)
{
    State& s = life.s;
    if (a == b || a >= s.companies.size() || b >= s.companies.size())
        return;
    const Company &x = s.companies[a], &y = s.companies[b];
    if (x.way == Way::Gone || y.way == Way::Gone || x.way == Way::Fights || !x.count || !y.count ||
        goes_with(x, b, y) || goes_with(y, a, x))
        return;
    if (y.way == Way::Fights && x.hazard != none8 && x.family != none8 && y.family == none8 && place != none)
        fights::begin(life, a, b, place, vertex, Cause::Beast);
    else if (y.way == Way::Fights)
        takes_a_side(life, a, b, place);
    else if (x.family != none8 && y.family != none8)
    {
        if (!((x.flags | y.flags) & Flags::Online))
            two_packs(life, a, b, place, vertex);
    }
    else if (x.family != none8)
        beasts_and_people(life, a, b, a, place, vertex);
    else if (y.family != none8)
        beasts_and_people(life, b, a, a, place, vertex);
    else if (read::truce(s, x.key, y.key, s.now))
        return;
    else if (frame::hostile(life, x, y))
        foes(life, a, b, place, vertex);
    else
        friends(life, a, b, place, vertex);
}

// One at a time, of those whom somebody at a base would miss, and never one the game or a script has a need of.
bool take(Life& life, const Index robbers, const Index robbed)
{
    State& s = life.s;
    if (robbers >= s.companies.size() || robbed >= s.companies.size())
        return false;
    const Company &x = s.companies[robbers], &y = s.companies[robbed];
    constexpr u16 busy = Flags::Online | Flags::Held | Flags::Asked | Flags::Protected | Flags::Foreign |
        Flags::Player | Flags::Led | Flags::Stranger | Flags::Resident | Flags::Captive;
    if ((x.flags | y.flags) & busy || y.count != 1 || y.first == none || x.home == none || x.home == y.home ||
        !robs(life, x, y) || goods::store_at(s, y.home) == ~0u)
        return false;
    const Person& he = s.people[y.first];
    if (he.freedom > Freedom::Household || he.marks & Marks::OnDuty ||
        std::ranges::any_of(s.companies, [&](const Company& other) {
            return other.way != Way::Gone && other.flags & Flags::Captive && other.with == robbers;
        }) ||
        !life.dice(s.companies[robbers]).chance(life.r.limit.captive))
        return false;
    companies::capture(life, robbed, robbers);
    return s.companies[robbed].flags & Flags::Captive;
}

void make_truce(Life& life, const Index a, const Index b, const Time until)
{
    State& s = life.s;
    if (a == b || a >= s.companies.size() || b >= s.companies.size() || until <= s.now)
        return;
    std::erase_if(s.truces, [&](const Truce& made) { return made.until <= s.now; });
    const Company &x = s.companies[a], &y = s.companies[b];
    const auto made = std::ranges::find_if(s.truces, [&](const Truce& one) {
        return (one.a == x.key && one.b == y.key) || (one.a == y.key && one.b == x.key);
    });
    if (made == s.truces.end())
        s.truces.push_back({x.key, y.key, until});
    else if (made->until < until)
        made->until = until;
    else
        return;
    if (x.object != 0xffff && y.object != 0xffff)
        life.intend(a, intent::Perform{intent::Act::Truce, y.object, until, x.place});
}

void break_truce(Life& life, const u32 a, const u32 b)
{
    State& s = life.s;
    const auto broken = [&](const Truce& made) { return (made.a == a && made.b == b) || (made.a == b && made.b == a); };
    if (!std::erase_if(s.truces, broken))
        return;
    const Index first = s.company_keyed(a), second = s.company_keyed(b);
    if (first == none || second == none || s.companies[first].object == 0xffff || s.companies[second].object == 0xffff)
        return;
    const u16 other = s.companies[second].object;
    life.intend(first, intent::Perform{intent::Act::TruceOver, other, s.now, s.companies[first].place});
}
} // namespace life::meetings
