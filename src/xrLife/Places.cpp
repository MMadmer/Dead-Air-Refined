// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "Systems.h"

namespace life::places
{
namespace
{
constexpr u32 nobody_yet = ~0u; // in Vacancy::company: data named somebody, and he did not come

// configs\engine\life_factions.ltx
struct Places
{
    u32 base_guards, base_posts_part, outpost_guards, owners, in_sight;
    s32 news_by_weight, news_of_blood, evening_chance;
    Ivector2 evening;
    Time looked_after, first_stay;

    void Read(const Tuning::Section& in)
    {
        in(base_guards, "base_guards");
        in(base_posts_part, "base_posts_part", 1);
        in(outpost_guards, "outpost_guards");
        in(owners, "owners", 1);
        in(in_sight, "in_sight");
        in(news_by_weight, "news_by_weight", 1);
        in(news_of_blood, "news_of_blood", 1, 1000);
        in(evening, "evening", 0, 23);
        in(evening_chance, "evening_chance", 0, 1000);
        read_time(in, looked_after, "looked_after", day);
        read_time(in, first_stay, "first_stay", hour);
    }
};
const Tuning::Table<Places> g_places{"engine_life_places"};

[[nodiscard]] const PlaceMeasures& measures(const Life& life) { return life.r.measures.places; }

u8 byte_of(const u32 count) { return u8(std::min(count, 255u)); }
void set_flag(u8& flags, const u8 flag, const bool on) { flags = u8(on ? flags | flag : flags & ~flag); }

bool of_people(const Company& c) { return c.way != Way::Gone && c.family == none8; }
bool speaks(const Life& life, const u8 community)
{
    return community < life.communities() && life.r.communities[community].speaks;
}

// Who is there. `joins` is entering and may not be in the list of the vertex yet; `without` is leaving.
void recount(Life& life, const Index place, const Index joins, const Index without)
{
    State& s = life.s;
    PlaceState& state = s.places[place];
    u32 stay = 0, packs = 0, owners = 0;
    bool joined = joins == none;
    const auto count = [&](const Index i, const Company& c) {
        if (i == without)
            return;
        joined = joined || i == joins;
        ++stay;
        if (c.family != none8)
            ++packs;
        else if (c.community == state.owner && state.owner != none8)
            owners += c.count;
    };
    each_at(s, life.m, place, count);
    if (!joined)
        count(joins, s.companies[joins]);
    state.stay = byte_of(stay);
    state.beasts = byte_of(packs);
    state.garrison = byte_of(owners);
}

// Whoever lives at a place, wherever they are, by communities.
std::array<u32, Limits::communities> living_at(const State& s, const Index place)
{
    std::array<u32, Limits::communities> living{};
    for (const Company& c : s.companies)
        if (of_people(c) && c.home == place && c.community < living.size())
            living[c.community] += c.count;
    return living;
}

// Who speaks for a community at a place: the leader of its largest company there.
Serial speaker(const Life& life, const Index place, const u8 community)
{
    const State& s = life.s;
    Serial who = nobody;
    u32 key = 0, most = 0;
    each_at(s, life.m, place, [&](Index, const Company& c) {
        if (c.family != none8 || c.community != community || c.count < most || (c.count == most && c.key > key))
            return;
        if (const Index leads = companies::leader(s, c); leads != none)
        {
            who = s.people[leads].serial;
            key = c.key;
            most = c.count;
        }
    });
    return who;
}

// People were killed here a short while ago, as far as it is known here.
bool bloody(const Life& life, const Index place)
{
    for (const u32 number : life.s.places[place].board)
        if (const Entry* e = life.s.entry(number); e && e->place == place &&
            since(life.s.now, e->time) < measures(life).blood_dries &&
            (e->kind == EntryKind::Killed || e->kind == EntryKind::Fought))
            return true;
    return false;
}

void ask_lines(Life& life, const Index place)
{
    life.s.places[place].asked = life.s.now;
    life.intend(intent::AskLines{place});
}

// It is somebody else's from now on; `joins` and `without` as in recount().
void change_hands(Life& life, const Index place, const u8 community, const bool told, const Index joins,
    const Index without)
{
    State& s = life.s;
    PlaceState& state = s.places[place];
    const u8 was = state.owner, is = community < life.communities() ? community : none8;
    if (is == was)
        return;
    set_flag(state.flags, PlaceFlags::Given, told);
    state.owner = is;
    state.changed = s.now;
    state.trouble = 0;
    recount(life, place, joins, without);
    if (!told)
        life.intend(intent::Own{place, is});
    // (While the world is composed this is how things are, not how they change.)
    if (!s.generation)
        return;

    const bool fell = is == none8 && bloody(life, place);
    set_flag(state.flags, PlaceFlags::Fallen, fell);
    factions::place_changed(life, place, was, is);
    ask_lines(life, place); // who is born here goes by the owner
    const u32 kinds = life.m.places[place].kinds;
    EntryKind kind = was == none8 ? EntryKind::PlaceSettled : EntryKind::PlaceTaken;
    if (is == none8)
        kind = fell ? EntryKind::PlaceLost : EntryKind::PlaceGiven;
    const u8 weight = kinds & Kinds::Base ? g_weights->base_changed :
        kinds & Kinds::Outpost ? g_weights->outpost_changed : g_weights->place_changed;
    const Serial who = is == none8 ? nobody : speaker(life, place, is);
    const Index vertex = life.m.places[place].vertex;
    journal::write(life, {.kind = kind, .weight = weight, .place = place, .vertex = vertex, .who = who,
        .about = is == none8 ? was : is, .flags = EntryFlags::Community});
}

void settle_owner(Life& life, const Index place, const Index joins, const Index without)
{
    State& s = life.s;
    PlaceState& state = s.places[place];
    recount(life, place, joins, without);
    if ((state.flags & PlaceFlags::Claimed) || (state.owner != none8 && state.garrison))
        return;
    // An owner whose people are out keeps his place; one who has nobody left does not (LIFE.md, 10).
    const std::array<u32, Limits::communities> living = living_at(s, place);
    if (state.owner < living.size() && living[state.owner])
        return;

    std::array<u32, Limits::communities> there{};
    const auto count = [&](const Index i, const Company& c) {
        if (i != without && c.family == none8 && c.community < there.size() && !(c.flags & Flags::Captive))
            there[c.community] += c.count;
    };
    each_at(s, life.m, place, count);
    const u32 least = to_hold(life, place);
    u8 next = none8;
    u32 most = 0;
    // A camp used by whoever comes has no owner: only who lives here counts, and somebody of them has to be here.
    for (u32 i = 0; i < life.communities(); ++i)
        if (there[i] && living[i] >= least && living[i] > most)
        {
            next = u8(i);
            most = living[i];
        }
    if (next == none8 && (state.flags & PlaceFlags::Given))
        return;
    if (next != state.owner)
        change_hands(life, place, next, false, joins, without);
}

// ---- what is known --------------------------------------------------------------------------------------------------

// Negative when it is forgotten. What tells of danger is kept longer: roads are chosen by it.
s32 worth(const Life& life, const u32 number)
{
    const Entry* e = life.s.entry(number);
    if (!e)
        return -1;
    s32 weight = g_places->news_by_weight * (e->weight + 1);
    switch (e->kind)
    {
    case EntryKind::Killed:
    case EntryKind::Lost:
    case EntryKind::Fought:
    case EntryKind::Fled:
    case EntryKind::Robbed:
    case EntryKind::PaidToll:
    case EntryKind::CaravanLost: weight *= g_places->news_of_blood; break;
    default: break;
    }
    return fallen(weight, since(life.s.now, e->time), measures(life).news_half);
}

// The most worth of `known` into `to`, the newest first; a 0 ends them.
void keep_best(const Life& life, xr_vector<u32>& known, const std::span<u32> to)
{
    std::ranges::sort(known, std::greater<>{});
    known.erase(std::unique(known.begin(), known.end()), known.end());
    std::erase_if(known, [&](const u32 number) { return !number || worth(life, number) < 0; });
    if (known.size() > to.size())
    {
        xr_vector<std::pair<s32, u32>> weighed;
        for (const u32 number : known)
            weighed.emplace_back(worth(life, number), number);
        std::ranges::sort(weighed, std::greater<>{});
        known.clear();
        for (size_t i = 0; i < to.size(); ++i)
            known.push_back(weighed[i].second);
        std::ranges::sort(known, std::greater<>{});
    }
    std::ranges::fill(to, 0u);
    std::ranges::copy(known, to.begin());
}

void put_on_board(Life& life, const Index place, const u32 entry)
{
    PlaceState& state = life.s.places[place];
    if (std::ranges::find(state.board, entry) != std::end(state.board))
        return;
    xr_vector<u32> known(std::begin(state.board), std::end(state.board));
    known.push_back(entry);
    keep_best(life, known, state.board);
}

// ---- those who are there already ------------------------------------------------------------------------------------

// Who comes in the evening sits down with somebody.
void evening(Life& life, const Index company, const Index place)
{
    State& s = life.s;
    const s32 clock = s32(hour_of(s.now));
    if (clock < g_places->evening.x || clock > g_places->evening.y || !speaks(life, s.companies[company].community))
        return;
    const Index guest = companies::leader(s, s.companies[company]);
    if (guest == none)
        return;
    xr_vector<std::pair<u32, Index>> hosts;
    each_at(s, life.m, place, [&](const Index i, const Company& c) {
        if (i == company || c.way != Way::Stays || c.family != none8 || !speaks(life, c.community) ||
            frame::hostile(life, s.companies[company], c))
            return;
        if (companies::leader(s, c) != none)
            hosts.emplace_back(c.key, i);
    });
    if (hosts.empty())
        return;
    std::ranges::sort(hosts);
    Dice dice = life.dice(s.companies[company]);
    if (!dice.chance(g_places->evening_chance))
        return;
    const Index table = hosts[dice.below(u32(hosts.size()))].second;
    const Index host = companies::leader(s, s.companies[table]);
    for (Index i = s.companies[company].first; i < s.people.size(); i = s.people[i].next)
        for (Index other = s.companies[table].first; other < s.people.size(); other = s.people[other].next)
        {
            people::tie(life, i, s.people[other].serial, TieKind::Friend, g_ties->evening);
            people::tie(life, other, s.people[i].serial, TieKind::Friend, g_ties->evening);
        }
    const Index vertex = life.m.places[place].vertex;
    journal::write(life, {.kind = EntryKind::Evening, .weight = g_weights->evening, .place = place, .vertex = vertex,
        .who = s.people[guest].serial, .whom = s.people[host].serial});
}

// ---- roles ----------------------------------------------------------------------------------------------------------

// The nearest source of a community; the nearest of all when data name none for it.
Index source_of(const Life& life, const u8 community, const Index place)
{
    Index best = none, any = none;
    u32 best_way = ~0u, any_way = ~0u;
    for (size_t i = 0; i < life.m.places.size(); ++i)
    {
        const Place& from = life.m.places[i];
        if (!(from.kinds & Kinds::Source) || i == place)
            continue;
        const u32 way = life.m.metres(Index(i), place);
        if ((from.sources & community_bit(community)) && way < best_way)
        {
            best = Index(i);
            best_way = way;
        }
        if (way < any_way)
        {
            any = Index(i);
            any_way = way;
        }
    }
    return best != none ? best : any;
}

void date(Life& life, const u32 vacancy, const Time comes)
{
    life.s.vacancies[vacancy].comes = comes;
    life.at(comes, EventKind::Succession, vacancy);
}

void bear(Life& life, const u32 vacancy)
{
    State& s = life.s;
    const Vacancy v = s.vacancies[vacancy];
    const Index from = source_of(life, v.community, v.place);
    const Intent& said = life.intend(intent::Bear{
        .place = v.place, .from = from, .community = v.community, .section = v.section, .since = s.now});
    s.births.push_back({.intent = said.number, .place = v.place, .from = from, .community = v.community,
        .vacancy = u16(vacancy), .since = s.now});
    // (Whether anybody came is heard long before that.)
    date(life, vacancy, s.now + measures(life).on_the_way);
}

void close(Vacancy& v)
{
    v.calling = none8;
    v.section = v.company = 0;
}

// Everybody who hears of it knows whom to ask from now on.
void tell_of(Life& life, const Index place, const Person& holds, const Serial was)
{
    const Index vertex = life.m.places[place].vertex;
    journal::write(life, {.kind = EntryKind::Succeeded, .weight = g_weights->succeeded, .place = place,
        .vertex = vertex, .who = holds.serial, .whom = was, .about = holds.community, .flags = EntryFlags::Community});
}

// Whoever was born for a role has come in: from now on it is his.
void take_roles(Life& life, const Index company, const Index place)
{
    State& s = life.s;
    for (Vacancy& v : s.vacancies)
    {
        if (v.calling == none8 || !v.company || v.company != s.companies[company].key || v.place != place)
            continue;
        Index holds = companies::leader(s, s.companies[company]);
        for (Index i = s.companies[company].first; i < s.people.size(); i = s.people[i].next)
            if (s.people[i].calling == v.calling)
            {
                holds = i;
                break;
            }
        if (holds == none)
            continue;
        Person& p = s.people[holds];
        p.calling = v.calling;
        p.home = place;
        if (v.calling < life.r.callings.size() && life.r.callings[v.calling].service)
            p.marks = u8(p.marks | Marks::Service);
        if (p.freedom >= Freedom::Tethered)
            set_flag(s.places[place].flags, PlaceFlags::Homes, true);
        const Serial was = v.was;
        close(v);
        tell_of(life, place, p, was);
        return;
    }
}

// An ordinary garrison is led by its best at once (LIFE.md, 5).
void promote(Life& life, const Index place, const Person& was)
{
    State& s = life.s;
    Index best = none;
    for (size_t i = 0; i < s.people.size(); ++i)
    {
        const Person& p = s.people[i];
        if (!p.alive() || p.serial == was.serial || p.community != was.community || p.freedom > Freedom::Household ||
            (p.marks & Marks::Service) || p.company >= s.companies.size() || people::trait(p, Trait::Loyalty) <= 0)
            continue;
        if (p.home != place && s.companies[p.company].home != place)
            continue;
        if (best == none || std::pair(p.rank, s.people[best].serial) > std::pair(s.people[best].rank, p.serial))
            best = Index(i);
    }
    if (best == none)
        return;
    s.people[best].calling = was.calling;
    tell_of(life, place, s.people[best], was.serial);
}
} // namespace

// ---- who holds what -------------------------------------------------------------------------------------------------

u32 garrison(const Life& life, const Index place, const Index without)
{
    if (place >= life.s.places.size() || life.s.places[place].owner == none8)
        return 0;
    u32 count = 0;
    each_at(life.s, life.m, place, [&](const Index i, const Company& c) {
        if (i != without && c.family == none8 && c.community == life.s.places[place].owner &&
            !(c.flags & Flags::Captive))
            count += c.count;
    });
    return count;
}

Held held(const Life& life, const Index region)
{
    Held count;
    for (size_t i = 0; i < life.m.places.size(); ++i)
    {
        const Place& place = life.m.places[i];
        if (place.region != region || life.s.places[i].owner == none8)
            continue;
        if (place.kinds & Kinds::Base)
            ++count.bases;
        else if (place.kinds & Kinds::Outpost)
            ++count.outposts;
    }
    return count;
}

u32 least_garrison(const Life& life, const Index place)
{
    if (place >= life.m.places.size())
        return 0;
    const Place& where = life.m.places[place];
    if (where.kinds & Kinds::Base)
        return std::max((u32(where.seats_of[u32(SeatKind::Post)]) + where.seats_of[u32(SeatKind::Lookout)]) /
            g_places->base_posts_part, g_places->base_guards);
    // (A camp has no household: whoever lives there may leave it empty for a day.)
    return where.kinds & Kinds::Outpost ? g_places->outpost_guards : 0;
}

u32 to_hold(const Life& life, const Index place) { return std::max(least_garrison(life, place), g_places->owners); }

template <class Spot>
bool seen_from_a_base(const Life& life, const Spot& spot)
{
    if (spot.level >= life.m.levels.size())
        return false;
    const Level& ground = life.m.levels[spot.level];
    for (u32 i = 0; i < ground.places; ++i)
    {
        const Index place = Index(ground.first_place + i);
        const Place& base = life.m.places[place];
        if (base.kinds & Kinds::Base && life.s.places[place].owner < life.communities() &&
            squared_metres(base, spot) < g_places->in_sight * g_places->in_sight)
            return true;
    }
    return false;
}

bool in_sight_of_a_base(const Life& life, const Place& place) { return seen_from_a_base(life, place); }
bool in_sight_of_a_base(const Life& life, const Vertex& vertex) { return seen_from_a_base(life, vertex); }

bool friendly(const Life& life, const u8 community, const Index place)
{
    if (place >= life.s.places.size() || community >= life.communities())
        return false;
    const PlaceState& state = life.s.places[place];
    if (state.owner == community)
        return true;
    // Neutral ground is open to all with whom words are possible at all.
    const bool neutral = life.m.places[place].kinds & Kinds::Neutral;
    if (neutral && !life.r.communities[community].speaks)
        return false;
    if (state.owner >= life.communities())
        return !state.beasts;
    if (neutral)
        return life.r.pair(community, state.owner).kind != PairKind::Blood;
    return !frame::hostile(life, community, state.owner);
}

void compose(Life& life)
{
    State& s = life.s;
    const size_t count = s.places.size(), communities = life.communities();
    xr_vector<u32> living(count * communities);
    for (PlaceState& state : s.places)
        state.stay = state.coming = state.beasts = state.garrison = 0;
    for (const Company& c : s.companies)
    {
        if (c.way == Way::Walks && c.goal < count)
            s.places[c.goal].coming = byte_of(s.places[c.goal].coming + 1u);
        // Who has no home yet counts where he is.
        const Index home = c.home != none ? c.home : c.place;
        if (of_people(c) && home < count && c.community < communities)
            living[home * communities + c.community] += c.count;
    }

    for (size_t i = 0; i < count; ++i)
    {
        // At the beginning whoever lives at a place holds it, be they few. What the scripts say stands while somebody
        // of that community is there; it is what they found, not an order.
        PlaceState& state = s.places[i];
        const std::span<const u32> here(living.data() + i * communities, communities);
        u8 owner = state.owner;
        if (!(state.flags & PlaceFlags::Claimed) && (owner >= communities || !here[owner]))
        {
            const auto most = std::ranges::max_element(here);
            owner = most != here.end() && *most > 1 ? u8(most - here.begin()) : none8;
        }
        if (owner != state.owner)
            life.intend(intent::Own{Index(i), owner});
        state.owner = state.first_owner = owner;
        state.changed = 0;
        state.asked = s.now;
        set_flag(state.flags, PlaceFlags::Given, false);
        recount(life, Index(i), none, none);
    }
    for (const Person& p : s.people)
        if (p.alive() && p.freedom >= Freedom::Tethered && p.home < count)
            set_flag(s.places[p.home].flags, PlaceFlags::Homes, true);
    for (size_t i = 0; i < s.regions.size(); ++i)
    {
        const Held now = held(life, Index(i));
        s.regions[i].outposts_start = now.outposts;
        s.regions[i].bases_start = now.bases;
    }
}

void own(Life& life, const Index place, const u8 community, const bool told)
{
    if (place < life.s.places.size())
        change_hands(life, place, community, told, none, none);
}

void review(Life& life, const Index place)
{
    if (place < life.s.places.size())
        settle_owner(life, place, none, none);
}

void frighten(Life& life, const Index place, const s32 fear)
{
    if (place >= life.s.places.size())
        return;
    PlaceState& state = life.s.places[place];
    state.fear = s16(std::clamp(read::fear(life.s, life.r, place, life.s.now) + fear, 0, measures(life).fear_most));
    state.feared = life.s.now;
}

// ---- who comes and goes ---------------------------------------------------------------------------------------------

void enter(Life& life, const Index company, const Index place)
{
    State& s = life.s;
    if (company >= s.companies.size() || place >= s.places.size())
        return;
    Company& c = s.companies[company];
    c.place = place;
    recount(life, place, company, none);
    const bool stranger = c.home == place && (c.flags & Flags::Stranger);
    if (c.home == place)
        c.flags = u16(c.flags & ~Flags::Stranger);
    if (c.family != none8)
        return;
    PlaceState& state = s.places[place];
    ++state.visits;
    set_flag(state.flags, PlaceFlags::Fallen, false);
    // Who has seen how many places: his home he knows, and turning round on the spot shows him nothing.
    if (s.generation && c.home != place && c.came_from != place)
        for (Index i = c.first; i < s.people.size(); i = s.people[i].next)
            if (u16& seen = s.pasts[i].places; seen != 0xffff)
                ++seen;
    if (c.home == place)
    {
        for (Index i = c.first; i < s.people.size(); i = s.people[i].next)
            if (s.people[i].freedom >= Freedom::Tethered && s.people[i].home == place)
                set_flag(state.flags, PlaceFlags::Homes, true);
        take_roles(life, company, place);
    }
    if (state.owner == none8 || !state.garrison)
        settle_owner(life, place, company, none);
    // Nobody sees them at the edge of the Zone: they have come in when they are where they will live.
    if (const Index leads = stranger ? companies::leader(s, s.companies[company]) : none; leads != none)
        journal::write(life, {.kind = EntryKind::CameIn, .weight = g_weights->came_in, .place = place,
            .vertex = life.m.places[place].vertex, .who = s.people[leads].serial,
            .about = s.people[leads].community, .flags = EntryFlags::Community});
    exchange(life, company, place);
    evening(life, company, place);
}

void leave(Life& life, const Index company)
{
    State& s = life.s;
    const Index place = company < s.companies.size() ? s.companies[company].place : none;
    if (place >= s.places.size())
        return;
    recount(life, place, none, company);
    if (s.companies[company].family != none8)
        return;
    if (s.places[place].owner != none8 && !s.places[place].garrison)
        settle_owner(life, place, none, company);
    else
        days::man(life, place, company);
}

// ---- the board ------------------------------------------------------------------------------------------------------

void exchange(Life& life, const Index company, const Index place)
{
    State& s = life.s;
    if (company >= s.companies.size() || place >= s.places.size())
        return;
    const Company& c = s.companies[company];
    PlaceState& state = s.places[place];
    if (!of_people(c) || !speaks(life, c.community) || !friendly(life, c.community, place))
        return;
    Known& own_news = s.known[company];
    xr_vector<u32> known(std::begin(state.board), std::end(state.board));
    known.insert(known.end(), std::begin(own_news.entries), std::end(own_news.entries));
    xr_vector<u32> for_them = known;
    keep_best(life, known, state.board);
    keep_best(life, for_them, own_news.entries);
}

void know(Life& life, const Index place, const u32 entry)
{
    const State& s = life.s;
    if (place >= s.places.size() || !entry)
        return;
    put_on_board(life, place, entry);
    const u8 owner = s.places[place].owner;
    if (owner >= life.communities() || !life.r.communities[owner].radio || !s.places[place].garrison)
        return;
    for (size_t i = 0; i < s.places.size(); ++i)
        if (i != place && s.places[i].owner == owner && (life.m.places[i].kinds & Kinds::Base))
            put_on_board(life, Index(i), entry);
}

// ---- births and roles -----------------------------------------------------------------------------------------------

void lines(Life& life, const fact::Lines& told)
{
    State& s = life.s;
    const size_t columns = size_t(life.communities()) + life.families(), row = told.place * columns;
    if (told.place >= s.places.size() || row + columns > s.lines.size())
        return;
    Communities opened = 0;
    for (size_t i = 0; i < columns; ++i)
    {
        const u8 admits = told.open && i < told.admitted.size() ? told.admitted[i] : 0;
        if (admits && !s.lines[row + i] && i < life.communities())
            opened |= community_bit(u8(i));
        s.lines[row + i] = admits;
    }
    s.places[told.place].asked = s.now;
    if (!opened)
        return;
    // A line that opens with a death is the word of data for a substitute.
    for (u32 i = 0; i < s.vacancies.size(); ++i)
    {
        const Vacancy& v = s.vacancies[i];
        const bool waits = v.calling != none8 && v.place == told.place && !v.section && !v.company;
        if (waits && (opened & community_bit(v.community)) &&
            std::ranges::none_of(s.births, [&](const Birth& birth) { return birth.vacancy == i; }))
            bear(life, i);
    }
}

void vacate(Life& life, const Index place, const Person& was, const Past& past)
{
    State& s = life.s;
    if (place >= s.places.size())
        return;
    // (A service data name no calling for is a service like any other.)
    u8 role = was.calling;
    if (role >= life.r.callings.size() && (was.marks & Marks::Service))
        role = u8(std::ranges::find(life.r.callings, true, &Calling::service) - life.r.callings.begin());
    if (role >= life.r.callings.size())
        return;
    const Calling& calling = life.r.callings[role];
    if (calling.leads && was.freedom <= Freedom::Household && !past.successor)
    {
        promote(life, place, was);
        return;
    }
    // Only a role of the place itself is missed: many a free man mends a rifle.
    if (!past.successor && (was.freedom < Freedom::Tethered || !(calling.service || calling.leads)))
        return;

    // Without a word of data the role stays empty: a name of a squad, or a birth line of the place that opens now.
    const Vacancy empty{.place = place, .calling = role, .community = was.community, .was = was.serial,
        .section = past.successor, .since = s.now};
    u32 row = 0;
    while (row < s.vacancies.size() && (s.vacancies[row].calling != none8 ||
        std::ranges::any_of(s.births, [&](const Birth& birth) { return birth.vacancy == row; })))
        ++row;
    if (row >= 0xffff)
        return;
    if (row == s.vacancies.size())
        s.vacancies.push_back(empty);
    else
        s.vacancies[row] = empty;
    if (empty.section)
    {
        Dice dice = life.dice(u32(EventKind::Succession), was.serial);
        date(life, row, s.now + Time(dice.between(s32(measures(life).comes_least), s32(measures(life).comes_most))));
    }
    else
    {
        date(life, row, s.now + measures(life).lines_wait);
        ask_lines(life, place);
    }
}

void succeed(Life& life, const u32 vacancy)
{
    State& s = life.s;
    if (vacancy >= s.vacancies.size())
        return;
    Vacancy& v = s.vacancies[vacancy];
    // (An event of the row's last tenant comes too early for the present one.)
    if (v.calling == none8 || s.now < v.comes)
        return;
    // Whom data named did not get here: another comes, but not for ever. Whom they did not name never comes.
    const bool named = v.section || v.company;
    const bool said = std::ranges::any_of(s.births, [&](const Birth& birth) { return birth.vacancy == vacancy; });
    if (!named || since(s.now, v.since) > measures(life).role_given_up)
        close(v);
    else if (said || (v.company && s.company_keyed(v.company) != none))
        date(life, vacancy, s.now + g_places->looked_after);
    else
    {
        v.company = 0;
        bear(life, vacancy);
    }
}

void born(Life& life, const Birth& birth, const Index company)
{
    State& s = life.s;
    const bool for_a_role = birth.vacancy < s.vacancies.size() && s.vacancies[birth.vacancy].calling != none8;
    if (company >= s.companies.size())
    {
        // Nobody came: the room is still there, and tomorrow somebody may be asked for elsewhere.
        if (birth.vacancy != 0xffff)
        {
            if (for_a_role)
            {
                s.vacancies[birth.vacancy].company = nobody_yet;
                date(life, birth.vacancy, s.now + g_places->looked_after);
            }
        }
        else if (birth.family < life.families())
        {
            const Index region = birth.place < life.m.places.size() ? life.m.places[birth.place].region : none;
            if (region < s.regions.size())
                s.accounts[size_t(region) * life.families() + birth.family].due += whole;
        }
        else if (birth.community < s.populations.size())
            s.populations[birth.community].due += whole;
        return;
    }

    // Whoever came is entered as what he is, whatever was asked for.
    Company& c = s.companies[company];
    c.flags = u16(c.flags | Flags::Stranger);
    if (birth.place < s.places.size())
        c.home = birth.place;
    if (for_a_role)
    {
        s.vacancies[birth.vacancy].company = c.key;
        date(life, birth.vacancy, s.now + measures(life).on_the_way);
    }
    if (c.family != none8)
        beasts::born(life, company);
    if (birth.place >= s.places.size())
        return; // (He has no first order, so he is asked what he wants as soon as this is entered.)
    if (birth.from < life.m.places.size() && birth.from != birth.place)
        companies::set_out(life, company, birth.place, none8, Urgency::Order, g_places->first_stay);
    else
        companies::stay(life, company, birth.place, s.now + g_places->first_stay);
}
} // namespace life::places
