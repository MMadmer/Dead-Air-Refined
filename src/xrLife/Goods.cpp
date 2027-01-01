// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "Systems.h"

#include <bit>

namespace life::goods
{
namespace
{
constexpr u32 no_store = ~0u;

constexpr u32 of_artefact = PlaceState::of_artefact;

// configs\engine\life_stores.ltx
struct Stores
{
    s32 index_empty, index_part, artefact_price, at_once, paid_meets, robbed, robbed_by_greed;
    Time no_caravans_at;
    u32 carriers_asked;
    s64 carrier_near;
    Ivector2 sale_rank, robbed_within;

    void Read(const Tuning::Section& in)
    {
        in(index_empty, "index_empty", 0);
        in(index_part, "index_part", 1);
        in(artefact_price, "artefact_price", 1);
        in(at_once, "at_once", 0);
        read_time(in, no_caravans_at, "no_caravans_at", hour);
        in(carriers_asked, "carriers_asked");
        in(carrier_near, "carrier_near", 1);
        in(sale_rank, "sale_rank", -100000, 100000);
        in(paid_meets, "paid_meets", 0, 1000);
        in(robbed, "robbed");
        in(robbed_by_greed, "robbed_by_greed");
        in(robbed_within, "robbed_within", 0, 1000);
    }
};
const Tuning::Table<Stores> g_stores{"engine_life_stores"};

struct Fields
{
    Ivector2 artefacts, calling, finds_within, worth, rank;
    s32 spots_part, grown_part, finds, finds_by_step;

    void Read(const Tuning::Section& in)
    {
        in(artefacts, "artefacts", 0, 1000);
        in(spots_part, "spots_part", 1);
        in(grown_part, "grown_part", 1);
        in(finds, "finds");
        in(finds_by_step, "finds_by_step");
        in(calling, "calling", 0, 1000000);
        in(finds_within, "finds_within", 0, 1000);
        in(worth, "worth", 0, 1000000);
        in(rank, "rank", -100000, 100000);
    }
};
const Tuning::Table<Fields> g_fields{"engine_life_fields"};

[[nodiscard]] const StoreMeasures& measures(const Life& life) { return life.r.measures.stores; }

// ---- a base ---------------------------------------------------------------------------------------------------------

struct Household
{
    u32 people = 0, wounded = 0;
};

struct Base
{
    u32 store = no_store;
    Index place = none;
    Household home;
    bool lives = false; // its faction does, or somebody at all
};

Base look(const Life& life, const u32 store)
{
    Base base;
    base.store = store;
    base.place = life.s.stores[store].place;
    for (const Person& person : life.s.people)
    {
        if (!person.alive() || person.home != base.place)
            continue;
        ++base.home.people;
        base.home.wounded += person.wounded(life.s.now) ? 1 : 0;
    }
    const u8 owner = life.s.places[base.place].owner;
    base.lives = base.home.people || (owner < life.s.populations.size() && life.s.populations[owner].alive);
    return base;
}

// What so many people need of a good in a day, thousandths of a load. A base trades with others too: one load at least.
s64 need(const Life& life, const u32 good, const u32 count)
{
    return std::max<s64>(s64(count) * life.r.goods[good].a_day, whole);
}

s32 days_of(const s64 loads, const s64 needed)
{
    return s32(std::clamp<s64>(loads * whole / needed, -100000000, 100000000));
}

s64 loads_of(const s32 held, const s64 needed) { return s64(held) * needed / whole; }

// What the outside lets a base have, by the age of the Zone.
s32 intended(const Life& life, const u32 good)
{
    return part(life.r.goods[good].meant_days, zone::curve(life, Curves::Supply));
}

u32 artefacts_row(const Life& life)
{
    u32 good = 0;
    while (good < life.r.goods.size() && !life.r.goods[good].artefact)
        ++good;
    return good;
}

// The one way a store changes: within its bounds, and the shelf hears of it.
void put(Life& life, const Base& base, const u32 good, const s32 change)
{
    const Good& row = life.r.goods[good];
    Store& store = life.s.stores[base.store];
    const s32 least = base.lives && !row.artefact ? std::max(row.least_days, 0) : 0;
    store.days[good] =
        std::clamp(store.days[good] + change, least, std::max(part(row.meant_days, measures(life).most_held), least));
    if (row.meant_days <= 0)
        return;
    const s32 index = std::clamp(g_stores->index_empty +
        ratio(store.days[good], row.meant_days) / g_stores->index_part, measures(life).least_index,
        measures(life).most_index);
    if (std::abs(index - store.index[good]) < measures(life).index_step)
        return;
    store.index[good] = index;
    life.intend(intent::Supply{base.place, u8(good), index});
}

// ---- a day ----------------------------------------------------------------------------------------------------------

void use(Life& life, const Base& base, const s32 share)
{
    for (u32 good = 0; good < life.r.goods.size(); ++good)
    {
        const Good& row = life.r.goods[good];
        if (row.artefact)
            continue;
        s64 used = s64(base.home.people) * row.a_day;
        if (good == Goods::Dressings)
            used += s64(base.home.wounded) * whole;
        put(life, base, good, -days_of(used * share / whole, need(life, good, base.home.people)));
    }
}

// Artefacts leave the Zone; what is paid for them comes back as what the base lacks most.
void sell_outside(Life& life, const Base& base, const s32 share)
{
    const u32 artefacts = artefacts_row(life);
    if (artefacts >= life.r.goods.size())
        return;
    const s32 gone =
        part(part(life.s.stores[base.store].days[artefacts], measures(life).leaves_a_day), std::min(share, whole));
    if (gone <= 0)
        return;
    s64 money = loads_of(gone, need(life, artefacts, base.home.people)) * life.r.goods[artefacts].price / whole;
    put(life, base, artefacts, -gone);
    for (size_t round = 0; round < life.r.goods.size() && money > 0; ++round)
    {
        u32 scarcest = u32(life.r.goods.size());
        s32 least = whole;
        for (u32 good = 0; good < life.r.goods.size(); ++good)
        {
            const s32 meant = intended(life, good);
            if (life.r.goods[good].artefact || life.r.goods[good].price <= 0 || meant <= 0)
                continue;
            if (const s32 left = ratio(life.s.stores[base.store].days[good], meant); left < least)
                least = left, scarcest = good;
        }
        if (scarcest == life.r.goods.size())
            return;
        const s64 needed = need(life, scarcest, base.home.people), price = life.r.goods[scarcest].price;
        const s64 lacking = loads_of(intended(life, scarcest) - life.s.stores[base.store].days[scarcest], needed);
        const s64 bought = std::min(lacking, money * whole / price);
        if (bought <= 0)
            return;
        put(life, base, scarcest, days_of(bought, needed));
        money -= bought * price / whole;
    }
}

// The outside reaches those who send no caravans, by air or by roads of their own, and of the others the base that lies
// nearest to a source of its faction.
bool reached_from_outside(const Life& life, const Index place)
{
    const u8 owner = life.s.places[place].owner;
    const u8 caravan = life.r.outing(OutingKind::Caravan);
    if (owner >= life.communities() || caravan == none8 || life.r.communities[owner].acts[caravan] == May::Never)
        return true;
    bool sources = false;
    for (size_t i = 0; i < life.m.places.size(); ++i)
    {
        const Place& source = life.m.places[i];
        if (!(source.kinds & Kinds::Source) || !(source.sources & community_bit(owner)))
            continue;
        sources = true;
        const u32 way = life.m.metres(Index(i), place);
        const bool nearer = std::ranges::any_of(life.s.stores, [&](const Store& other) {
            return other.place != place && life.s.places[other.place].owner == owner &&
                life.m.metres(Index(i), other.place) < way;
        });
        if (way != ~0u && !nearer)
            return true;
    }
    return !sources;
}

void land(Life& life, const Base& base, const s32 share)
{
    for (u32 good = 0; good < life.r.goods.size(); ++good)
    {
        const s32 lacking = intended(life, good) - life.s.stores[base.store].days[good];
        if (!life.r.goods[good].artefact && lacking > 0)
            put(life, base, good, std::min(lacking, part(measures(life).landed_a_day, share)));
    }
}

// ---- caravans -------------------------------------------------------------------------------------------------------

constexpr u32 packed(const u32 good, const s32 amount) { return good << 24 | (u32(std::max(amount, 0)) & 0xffffff); }
constexpr u32 good_in(const u32 loads) { return loads >> 24; }
constexpr s32 days_in(const u32 loads) { return s32(loads & 0xffffff); }

bool goes_with(const Company& company, const Index lead)
{
    return company.way != Way::Gone && company.flags & Flags::Led && company.with == lead;
}

// Whom a company goes with, itself otherwise.
const Company& ahead_of(const State& s, const Company& company)
{
    return company.flags & Flags::Led && company.with < s.companies.size() ? s.companies[company.with] : company;
}

bool under_way(const Life& life, const Company& company)
{
    const u8 outing = ahead_of(life.s, company).outing;
    return company.way != Way::Gone && company.loads && outing < life.r.outings.size() &&
        life.r.outings[outing].kind == OutingKind::Caravan;
}

Serial leader_of(const State& s, const Index company)
{
    const Index person = companies::leader(s, s.companies[company]);
    return person == none ? nobody : s.people[person].serial;
}

void expected_no_more(State& s, const Company& company, const u32 good)
{
    const u32 store = company.purpose < none ? store_at(s, Index(company.purpose)) : no_store;
    if (store != no_store)
        s.stores[store].ordered &= u8(~(1u << good));
}

void unload(Life& life, const Index company, const Base& base)
{
    State& s = life.s;
    const bool sent = under_way(life, s.companies[company]);
    const u32 loads = std::exchange(s.companies[company].loads, 0u);
    const u32 good = good_in(loads);
    if (!loads || good >= life.r.goods.size())
        return;
    if (sent)
        expected_no_more(s, s.companies[company], good);
    const s64 brought = loads_of(days_in(loads), need(life, good, u32(life.r.limit.caravan_people)));
    put(life, base, good, days_of(brought, need(life, good, base.home.people)));
    journal::write(life, {.kind = EntryKind::Delivered, .weight = g_weights->delivered, .place = base.place,
        .vertex = s.companies[company].vertex, .who = leader_of(s, company), .about = good,
        .amount = s32(brought / whole)});
}

// A caravan that gave up its way leaves what it carries at the first base of friends it stays at.
void take_in(Life& life, const Base& base)
{
    for (size_t i = 0; i < life.s.companies.size(); ++i)
    {
        const Company& company = life.s.companies[i];
        if (company.way == Way::Stays && company.loads && company.place == base.place && !under_way(life, company) &&
            places::friendly(life, company.community, base.place))
            unload(life, Index(i), base);
    }
}

// What was sent for and is with nobody any more has been lost on the way.
void count_the_coming(Life& life, const Base& base)
{
    const u8 ordered = life.s.stores[base.store].ordered;
    if (!ordered)
        return;
    u8 coming = 0;
    for (const Company& company : life.s.companies)
        if (company.purpose == base.place && under_way(life, company))
            coming |= u8(1u << good_in(company.loads));
    life.s.stores[base.store].ordered = u8(ordered & coming);
    const u32 lost = ordered & ~u32(coming);
    for (u32 good = 0; good < life.r.goods.size(); ++good)
        if (lost >> good & 1)
            journal::write(life, {.kind = EntryKind::CaravanLost, .weight = g_weights->caravan_lost,
                .place = base.place, .about = good});
}

bool free_to_carry(const Life& life, const Company& company, const u8 caravan, const Index goal)
{
    constexpr u16 bound = Flags::Held | Flags::Asked | Flags::Protected | Flags::Foreign | Flags::Stranger |
        Flags::Led | Flags::Hides | Flags::Camping | Flags::Player | Flags::Resident | Flags::Awaits;
    if (company.way != Way::Stays || company.family != none8 || company.place == none || company.place == goal ||
        company.flags & bound || company.loads || company.community >= life.communities() ||
        life.r.communities[company.community].acts[caravan] == May::Never)
        return false;
    // Whoever is out for something of his own does that first.
    if (company.outing != none8 && company.place != company.home)
        return false;
    return companies::fit(life, company) != 0;
}

bool own_source(const Life& life, const Index place, const u8 community)
{
    const Place& where = life.m.places[place];
    return where.kinds & Kinds::Source && where.sources & community_bit(community);
}

// How many days of a good can be loaded where a company stands: from outside at a source of its own, else out of a
// store that has enough left. `rich` is how well off that place is.
s32 to_load(const Life& life, const Index place, const u8 community, const u32 good, s32& rich)
{
    if (own_source(life, place, community))
    {
        rich = zone::curve(life, Curves::Supply);
        return part(life.r.limit.caravan_days, rich);
    }
    const u32 store = store_at(life.s, place);
    if (store == no_store || !places::friendly(life, community, place))
        return 0;
    const Base from = look(life, store);
    const s64 loads = loads_of(life.r.limit.caravan_days, need(life, good, u32(life.r.limit.caravan_people)));
    const s32 left = life.s.stores[store].days[good] - days_of(loads, need(life, good, from.home.people));
    rich = ratio(left, intended(life, good));
    return rich >= measures(life).kept_back ? life.r.limit.caravan_days : 0;
}

// Couriers with whoever guards them set out from where they are; false when they are too few or cannot.
bool dispatch(Life& life, const Base& base, const Index first, const u8 caravan, const std::array<u32, 2>& wanted)
{
    State& s = life.s;
    const Outing& row = life.r.outings[caravan];
    const Index from = s.companies[first].place;
    const u8 community = s.companies[first].community;

    s32 spare = s32(s.places[from].garrison) - s32(places::least_garrison(life, from));
    u32 count = 0;
    xr_vector<Index> party;
    const auto take = [&](const Index i) {
        const Company& company = s.companies[i];
        const u32 more = companies::fit(life, company);
        if (count + more > row.most || (company.flags & Flags::Household && s32(more) > spare))
            return;
        if (company.flags & Flags::Household)
            spare -= s32(more);
        count += more;
        party.push_back(i);
    };
    take(first);
    if (party.empty())
        return false;
    for (size_t i = 0; i < s.companies.size() && count < row.least; ++i)
        if (i != first && s.companies[i].place == from && s.companies[i].community == community &&
            free_to_carry(life, s.companies[i], caravan, base.place))
            take(Index(i));
    if (count < row.least)
        return false;
    // Nobody goes behind one of a lower step.
    const auto step = [&](const Index i) { return s.companies[i].step; };
    std::iter_swap(party.begin(), std::ranges::max_element(party, {}, step));
    const Index lead = party.front();

    // The frame looks at those who go together as at one: they are asked about as if they went already.
    for (size_t i = 1; i < party.size(); ++i)
        s.companies[party[i]].with = lead;
    const auto may = [&](const Index i) { return frame::may(life, i, caravan, base.place); };
    const bool admitted = std::ranges::all_of(party, may);
    for (size_t i = 1; i < party.size(); ++i)
        s.companies[party[i]].with = none;
    if (!admitted)
        return false;

    // Loaded companies are slower: they are loaded before the way is reckoned.
    for (size_t i = 0; i < party.size() && i < wanted.size(); ++i)
    {
        s32 rich = 0;
        if (wanted[i] >= life.r.goods.size())
            break;
        if (const s32 amount = to_load(life, from, community, wanted[i], rich); amount > 0)
            s.companies[party[i]].loads = packed(wanted[i], amount);
    }
    const Time stay = Time(life.dice(s.companies[lead]).between(s32(row.stay_least), s32(row.stay_most)));
    companies::set_out(life, lead, base.place, caravan, Urgency::Order, stay);
    // (Without a way there it has chosen something else.)
    if (s.companies[lead].way != Way::Walks || s.companies[lead].goal != base.place ||
        s.companies[lead].outing != caravan)
    {
        for (const Index i : party)
            s.companies[i].loads = 0;
        return false;
    }
    for (size_t i = 1; i < party.size(); ++i)
        companies::follow(life, party[i], lead);

    const u32 store = store_at(s, from);
    const bool outside = own_source(life, from, community);
    u32 told = u32(life.r.goods.size());
    s32 loads_told = 0;
    for (const Index i : party)
    {
        Company& company = s.companies[i];
        company.purpose = base.place;
        if (!company.loads)
            continue;
        const u32 good = good_in(company.loads);
        const s64 loads = loads_of(days_in(company.loads), need(life, good, u32(life.r.limit.caravan_people)));
        s.stores[base.store].ordered |= u8(1u << good);
        if (told == life.r.goods.size())
            told = good, loads_told = s32(loads / whole);
        if (!outside && store != no_store)
        {
            const Base giver = look(life, store);
            put(life, giver, good, -days_of(loads, need(life, good, giver.home.people)));
        }
    }
    journal::write(life, {.kind = EntryKind::Ordered, .weight = g_weights->caravan_ordered, .place = base.place,
        .vertex = s.companies[lead].vertex, .who = leader_of(s, lead), .about = told, .amount = loads_told});
    meetings::head_on(life, lead); // now that it is together
    return true;
}

void send_for(Life& life, const Base& base)
{
    const State& s = life.s;
    const u8 caravan = life.r.outing(OutingKind::Caravan);
    // (One caravan at a time: it has room for two kinds.)
    if (caravan == none8 || s.stores[base.store].ordered)
        return;
    const u32 count = u32(life.r.goods.size());
    std::array<u32, 2> wanted{count, count};
    for (u32& kind : wanted)
    {
        s32 least = life.r.limit.order_below;
        u32 scarcest = count;
        for (u32 good = 0; good < count; ++good)
        {
            const s32 meant = intended(life, good);
            if (life.r.goods[good].artefact || good == wanted[0] || meant <= 0)
                continue;
            if (const s32 left = ratio(s.stores[base.store].days[good], meant); left < least)
                least = left, scarcest = good;
        }
        kind = scarcest;
    }
    if (wanted[0] == count)
        return;

    struct Carrier
    {
        s64 fitness = 0;
        Index company = none;
    };
    xr_vector<Carrier> carriers;
    for (size_t i = 0; i < s.companies.size(); ++i)
    {
        const Company& company = s.companies[i];
        if (!free_to_carry(life, company, caravan, base.place))
            continue;
        const u32 way = life.m.metres(company.place, base.place);
        s32 rich = 0;
        if (way == ~0u || to_load(life, company.place, company.community, wanted[0], rich) <= 0)
            continue;
        const Index lead = companies::leader(s, company);
        const u8 calling = lead == none ? none8 : s.people[lead].calling;
        const s64 liking = calling < life.r.callings.size() ? life.r.callings[calling].outings[caravan] : whole;
        if (const s64 fitness = liking * rich * 16 / (g_stores->carrier_near + way); fitness > 0)
            carriers.push_back({fitness, Index(i)});
    }
    std::ranges::sort(carriers, [](const Carrier& a, const Carrier& b) {
        return a.fitness != b.fitness ? a.fitness > b.fitness : a.company < b.company;
    });
    for (size_t i = 0; i < carriers.size() && i < g_stores->carriers_asked; ++i)
        if (dispatch(life, base, carriers[i].company, caravan, wanted))
            return;
}

// Every base looks through its store at an hour of its own at which a caravan may set out.
u32 hour_of_day(const Life& life, const Index place)
{
    const u8 caravan = life.r.outing(OutingKind::Caravan);
    const u32 hours = caravan == none8 ? 0 : life.r.outings[caravan].hours & 0xffffff;
    u32 at = hours ? place % u32(std::popcount(hours)) : 0;
    for (u32 clock = 0; clock < 24; ++clock)
        if (hours >> clock & 1 && !at--)
            return clock * hour + place * 7u % 60 * minute;
    return g_stores->no_caravans_at;
}

// ---- a person -------------------------------------------------------------------------------------------------------

u32 price_of(const Life& life, const Base& base, const u32 good)
{
    const s32 lacking = std::max(whole - life.s.stores[base.store].index[good], 0);
    const s32 dearer = measures(life).scarcity * lacking / (whole - measures(life).least_index);
    return u32(std::max(part(life.r.goods[good].price, whole + dearer), 0));
}

// So many of a good as he lacks, the store can spare and he can pay; who lives here takes them out of the common store.
u32 buy(Life& life, const Index person, const Base& base, const u32 good, const u32 lacks, const u32 in_a_load)
{
    if (!lacks || good >= life.r.goods.size())
        return 0;
    const s64 needed = need(life, good, base.home.people);
    const s32 bound = base.lives ? std::max(life.r.goods[good].least_days, 0) : 0;
    const s32 spare = life.s.stores[base.store].days[good] - bound;
    if (spare <= 0)
        return 0;
    const bool own = life.s.people[person].home == base.place;
    const u32 price = own ? 0 : price_of(life, base, good);
    u32 loads = std::min((lacks + in_a_load - 1) / in_a_load, u32(loads_of(spare, needed) / whole));
    if (price)
        loads = std::min(loads, life.s.people[person].purse / price);
    if (!loads)
        return 0;
    if (price)
        people::earn(life, person, -s32(loads * price));
    put(life, base, good, -days_of(s64(loads) * whole, needed));
    return loads * in_a_load;
}

void supply(Life& life, const Index person, const Base& base, const Load load, const u32 good, const u32 meant,
    const u32 in_a_load)
{
    const u32 has = carried(life.s.pasts[person], load);
    if (has >= meant)
        return;
    const u32 bought = buy(life, person, base, good, meant - has, in_a_load);
    carry(life.s.pasts[person], load, has + bought);
}

s32 price_of_artefact(const Life& life)
{
    const u32 row = artefacts_row(life);
    const s32 price = row < life.r.goods.size() ? life.r.goods[row].price : 0;
    return price > 0 ? price : g_stores->artefact_price;
}

// What an emission brings to a field, as PlaceState::stock counts.
void grow(Life& life, const Index field)
{
    constexpr u32 question = 0x67726f77;
    const s32 spots = life.m.places[field].seats_of[u32(SeatKind::Field)];
    const s32 most = part(of_artefact *
        std::clamp(1 + spots / g_fields->spots_part, g_fields->artefacts.x, g_fields->artefacts.y),
        zone::curve(life, Curves::Yield));
    const s32 grown = life.dice(question, field).between(most / g_fields->grown_part, most);
    u16& stock = life.s.places[field].stock;
    stock = u16(std::max<s32>(stock, std::min(stock + grown, most)));
}

xr_vector<Index> members(const State& s, const Index company)
{
    xr_vector<Index> all;
    for (Index i = s.companies[company].first; i != none; i = s.people[i].next)
        if (s.people[i].alive())
            all.push_back(i);
    return all;
}
} // namespace

u32 store_at(const State& s, const Index place)
{
    for (u32 i = 0; i < s.stores.size(); ++i)
        if (s.stores[i].place == place && place != none)
            return i;
    return no_store;
}

// ---- the world ------------------------------------------------------------------------------------------------------

void compose(Life& life)
{
    State& s = life.s;
    s.stores.clear();
    open(life);
    for (size_t i = 0; i < life.m.places.size(); ++i)
        if (life.m.places[i].kinds & Kinds::Field)
            grow(life, Index(i));
}

void open(Life& life)
{
    State& s = life.s;
    for (size_t i = 0; i < life.m.places.size(); ++i)
    {
        if (!(life.m.places[i].kinds & Kinds::Base) || store_at(s, Index(i)) != no_store)
            continue;
        // At the start a base has what it is meant to have: its shelf is the one of the trade files.
        Store& store = s.stores.emplace_back();
        store.place = Index(i);
        store.at = s.now;
        for (size_t good = 0; good < life.r.goods.size(); ++good)
            store.days[good] = std::max(life.r.goods[good].meant_days, 0);
        // (The days of a new world begin all together: World.cpp.)
        if (!s.generation)
            continue;
        if (s.places[i].first_owner == none8)
            s.places[i].first_owner = s.places[i].owner;
        const u32 row = u32(s.stores.size() - 1);
        life.at(next_at(s.now, hour_of_day(life, store.place)), EventKind::Stock, row);
    }
}

void day(Life& life, const u32 store)
{
    State& s = life.s;
    if (store >= s.stores.size())
        return;
    life.at(next_at(s.now, hour_of_day(life, s.stores[store].place)), EventKind::Stock, store);
    const s32 share = s32(std::min<s64>(s64(since(s.now, s.stores[store].at)) * whole / life::day,
        g_stores->at_once));
    s.stores[store].at = s.now;

    const Base base = look(life, store);
    take_in(life, base);
    if (base.lives)
    {
        use(life, base, share);
        sell_outside(life, base, share);
        if (reached_from_outside(life, base.place))
            land(life, base, share);
    }
    count_the_coming(life, base);
    if (base.lives)
        send_for(life, base);
    journal::offers(life, store);
}

// ---- outings --------------------------------------------------------------------------------------------------------

void trade(Life& life, const Index person, const Index place)
{
    State& s = life.s;
    const u32 store = store_at(s, place);
    if (store == no_store || person >= s.people.size() || !s.people[person].alive())
        return;
    // Near the player things change hands, and the scripts see to it.
    if (s.people[person].marks & Marks::Online)
        return;
    const Base base = look(life, store);
    if (const u32 valuables = carried(s.pasts[person], Load::Valuables))
    {
        carry(s.pasts[person], Load::Valuables, 0);
        const s32 paid_for = s32(valuables * money_of_valuable);
        if (const u32 good = artefacts_row(life); good < life.r.goods.size())
        {
            const s64 loads = s64(paid_for) * whole / price_of_artefact(life);
            put(life, base, good, days_of(loads, need(life, good, base.home.people)));
        }
        people::earn(life, person, paid_for);
        const s32 gained = roll(life.dice(s.people[person]), g_stores->sale_rank);
        people::rise(life, person, gained);
        // (With what he was paid his dream may have come true.)
        if (!s.people[person].alive())
            return;
    }
    const u32 dressings = measures(life).dressings + (s.people[person].wounded(s.now) ? 1 : 0);
    supply(life, person, base, Load::Meals, Goods::Meals, measures(life).meals, 1);
    supply(life, person, base, Load::Dressings, Goods::Dressings, dressings, 1);
    supply(life, person, base, Load::Rounds, Goods::Rounds, measures(life).loads_of_rounds * g_loads->rounds,
        g_loads->rounds);
}

void deliver(Life& life, const Index company, const Index place)
{
    const u32 store = store_at(life.s, place);
    if (store == no_store || company >= life.s.companies.size() ||
        !places::friendly(life, life.s.companies[company].community, place))
        return;
    const Base base = look(life, store);
    unload(life, company, base);
    for (size_t i = 0; i < life.s.companies.size(); ++i)
        if (goes_with(life.s.companies[i], company))
            unload(life, Index(i), base);
}

namespace
{
// Of those who go together: whoever goes first, or it alone.
Index lead_of(const State& s, const Index company)
{
    const Company& c = s.companies[company];
    return c.flags & Flags::Led && c.with < s.companies.size() ? c.with : company;
}

bool bears_loads(const State& s, const Index company)
{
    const Index lead = lead_of(s, company);
    return s.companies[lead].loads || std::ranges::any_of(s.companies, [&](const Company& other) {
        return other.way != Way::Gone && other.loads && goes_with(other, lead);
    });
}
} // namespace

void rob(Life& life, const Index robbers, const Index robbed)
{
    State& s = life.s;
    if (robbers >= s.companies.size() || robbed >= s.companies.size() || robbers == robbed)
        return;
    const xr_vector<Index> takers = members(s, robbers);
    if (takers.empty())
        return;
    s32 greed = 0;
    for (const Index taker : takers)
        greed += people::trait(s.people[taker], Trait::Greed);
    const s32 share = std::clamp(g_stores->robbed + g_stores->robbed_by_greed * greed / s32(takers.size()),
        g_stores->robbed_within.x, g_stores->robbed_within.y);
    const Serial by = leader_of(s, robbers), whom = leader_of(s, robbed);
    const u8 his = s.companies[robbers].community, theirs = s.companies[robbed].community;
    const Index place = s.companies[robbed].place, vertex = s.companies[robbed].vertex;

    // (The purse and the bag of one near the player are things: what he hands over the scripts tell as fact::Paid.)
    s64 money = 0, valuables = 0;
    for (const Index victim : members(s, robbed))
    {
        if (s.people[victim].marks & Marks::Online)
            continue;
        const s32 taken = part(s.people[victim].purse, share);
        money += taken;
        valuables += carried(s.pasts[victim], Load::Valuables);
        carry(s.pasts[victim], Load::Valuables, 0);
        if (taken > 0)
            people::earn(life, victim, -taken);
    }

    // The whole caravan is one: whoever goes with the robbed company loses its load too. The base that waits for it
    // learns of it when it counts what has come.
    const Index lead = lead_of(s, robbed);
    u32 stolen = u32(life.r.goods.size());
    s64 stolen_loads = 0;
    for (size_t i = 0; i < s.companies.size(); ++i)
    {
        Company& company = s.companies[i];
        if (company.way == Way::Gone || !company.loads || (i != lead && !goes_with(company, lead)))
            continue;
        const u32 loads = std::exchange(company.loads, 0u), good = good_in(loads);
        if (good >= life.r.goods.size())
            continue;
        const s64 amount = loads_of(days_in(loads), need(life, good, u32(life.r.limit.caravan_people)));
        valuables += amount * life.r.goods[good].price / whole * life.r.limit.robbed_share / whole /
            money_of_valuable;
        if (stolen == life.r.goods.size())
            stolen = good, stolen_loads = amount / whole;
    }

    const s64 count = s64(takers.size());
    for (size_t i = 0; i < takers.size(); ++i)
    {
        if (!s.people[takers[i]].alive() || s.people[takers[i]].marks & Marks::Online)
            continue;
        const s64 of_money = money / count + (i ? 0 : money % count);
        const s64 of_valuables = valuables / count + (i ? 0 : valuables % count);
        Past& past = s.pasts[takers[i]];
        carry(past, Load::Valuables, carried(past, Load::Valuables) + u32(std::min<s64>(of_valuables, 0xffff)));
        if (of_money > 0)
            people::earn(life, takers[i], s32(of_money));
    }

    if (stolen < life.r.goods.size())
    {
        if (his != theirs && his < life.communities() && theirs < life.communities())
            factions::tension(life, his, theirs, life.r.limit.tension_robbed);
        journal::write(life, {.kind = EntryKind::Robbed, .cause = Cause::Person,
            .weight = g_weights->caravan_robbed, .place = place, .vertex = vertex, .who = whom, .whom = by,
            .about = stolen, .amount = s32(stolen_loads)});
    }
    else
        journal::write(life, {.kind = EntryKind::Robbed, .cause = Cause::Person,
            .weight = g_weights->purse_robbed, .place = place, .vertex = vertex, .who = whom, .whom = by,
            .about = his, .flags = EntryFlags::Community, .amount = s32(money)});
}

void search(Life& life, const Index company, const Index field)
{
    State& s = life.s;
    // (Near the player it is picked up by hand: fact::Found.)
    if (company >= s.companies.size() || field >= s.places.size() || s.companies[company].flags & Flags::Online)
        return;
    const u8 row = life.r.outing(OutingKind::Search);
    const Fields& m = *g_fields;
    u32 left = s.places[field].stock / of_artefact;
    xr_vector<Index> finders;
    for (const Index i : members(s, company))
    {
        Person& person = s.people[i];
        if (!left || person.wounded(s.now))
            continue;
        const s32 liking = person.calling < life.r.callings.size() && row != none8 ?
            life.r.callings[person.calling].outings[row] : whole;
        // Whoever is no seeker at all guards the others.
        if (liking <= 0)
            continue;
        Dice dice = life.dice(person);
        if (!dice.chance(std::clamp(part(m.finds + m.finds_by_step * person.step,
                std::clamp(liking, m.calling.x, m.calling.y)), m.finds_within.x, m.finds_within.y)))
            continue;
        --left;
        Past& past = s.pasts[i];
        const s32 worth = part(price_of_artefact(life), roll(dice, m.worth));
        carry(past, Load::Valuables, carried(past, Load::Valuables) + u32(std::max(worth / money_of_valuable, 1)));
        past.artefacts = u16(std::min(past.artefacts + 1, 0xffff));
        finders.push_back(i);
    }
    if (finders.empty())
        return;
    PlaceState& state = s.places[field];
    state.stock = u16(state.stock - of_artefact * finders.size());
    life.intend(intent::Stocked{field, u16(state.stock / of_artefact)});
    const u8 weight = u8(g_weights->found + g_weights->found_for_each *
        std::min<size_t>(finders.size(), g_weights->found_counted));
    journal::write(life, {.kind = EntryKind::Found, .weight = weight, .place = field,
        .vertex = s.companies[company].vertex, .who = s.people[finders.front()].serial, .amount = s32(finders.size())});
    for (const Index finder : finders)
    {
        const s32 gained = roll(life.dice(s.people[finder]), m.rank);
        people::rise(life, finder, gained);
    }
}

void fill(Life& life, const Index field)
{
    if (field >= life.s.places.size() || !(life.m.places[field].kinds & Kinds::Field))
        return;
    const u32 before = life.s.places[field].stock / of_artefact;
    grow(life, field);
    if (const u32 now = life.s.places[field].stock / of_artefact; now != before)
        life.intend(intent::Stocked{field, u16(now)});
}

// ---- what the player and those near him did -------------------------------------------------------------------------

void traded(Life& life, const fact::Traded& fact)
{
    const u32 store = store_at(life.s, fact.place);
    if (store == no_store || fact.good >= life.r.goods.size())
        return;
    const Base base = look(life, store);
    put(life, base, fact.good, days_of(fact.loads, need(life, fact.good, base.home.people)));
}

void found(Life& life, const fact::Found& fact)
{
    State& s = life.s;
    const bool player = fact.object == 0xffff || !fact.object;
    const Index person = player ? none : s.person_of(fact.object);
    if (fact.place < s.places.size())
    {
        u16& stock = s.places[fact.place].stock;
        stock = u16(stock - std::min<u32>(stock, fact.artefacts * of_artefact));
    }
    if (person != none)
        s.pasts[person].artefacts = u16(std::min<u32>(s.pasts[person].artefacts + fact.artefacts, 0xffff));
    if (player || person != none)
        journal::write(life, {.kind = EntryKind::Found, .cause = player ? Cause::Player : Cause::Person,
            .weight = g_weights->found_near, .place = fact.place,
            .vertex = fact.place < life.m.places.size() ? life.m.places[fact.place].vertex : none,
            .who = player ? the_player : s.people[person].serial, .amount = fact.artefacts});
}

// `object` paid `squad`; the money has changed hands already, and the purses have told of it (fact::Gained). Without a
// squad it is what he himself was given.
void paid(Life& life, const fact::Paid& fact)
{
    State& s = life.s;
    const bool player = fact.object == 0xffff || !fact.object;
    const Index payer = player ? none : s.person_of(fact.object), company = s.company_of(fact.squad);
    const Serial who = player ? the_player : payer != none ? s.people[payer].serial : nobody;
    const u32 money = u32(std::max(fact.money, 0));
    if (company == none)
    {
        if (payer != none && money)
            people::satisfy(life, s.people[payer], Need::Pay, g_stores->paid_meets);
        return;
    }
    for (const Index i : members(s, company))
        if (money)
            people::satisfy(life, s.people[i], Need::Pay, g_stores->paid_meets);
    if (who != nobody)
        std::erase_if(s.pursuits, [&](const Pursuit& pursuit) {
            return pursuit.company == s.companies[company].key && pursuit.whom == who;
        });
    if (fact.toll)
    {
        const Company& takers = s.companies[company];
        const Cause cause = player ? Cause::Player : Cause::Person;
        journal::write(life, {.kind = EntryKind::PaidToll, .cause = cause, .weight = g_weights->toll_paid,
            .place = takers.place, .vertex = takers.vertex, .who = who, .whom = leader_of(s, company),
            .about = takers.community, .flags = EntryFlags::Community, .amount = s32(money)});
        if (const Index robbed = payer != none ? s.people[payer].company : none; robbed < s.companies.size())
        {
            // The money has changed hands before the eyes of the player; what a caravan carries is no thing there.
            if (bears_loads(s, robbed))
                rob(life, company, robbed);
            meetings::make_truce(life, robbed, company, s.now + life.r.limit.paid);
        }
    }
}
} // namespace life::goods
