// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Beasts (LIFE.md, 11). How many there are is an account for each region and family with a closed form of growth; where
// they are is the day of a pack: a home, hours, hunger, fear. A pack lives until it dies, and the young are born where
// others live.

#include "stdafx.h"
#include "Systems.h"

#include <array>
#include <bit>

namespace life::beasts
{
namespace
{
constexpr s64 most_packs = 2000;       // of one family in one region, the bound of the arithmetic
constexpr u16 of_no_account = Flags::Held | Flags::Asked | Flags::Protected | Flags::Player;

// configs\engine\life_packs.ltx
struct Packs
{
    s32 grade_adds, hungry_reach, starving_reach, graze_chance, roam_chance, wider_hungry, wider_most, wave_certain,
        lair_weight, flight_weight, roam_weight, calmer, named_lair, abroad_chance;
    u32 starves_after, least_reach, farther, smells, smells_least, bodies_looked, crowd, company_near, overfull_from;
    s64 way_thins, body_weight, prey_weight, people_weight, walls_count, lair_near;
    Ivector2 away_hunting, away_roaming, at_home, hours_begin, flees_for, lies_down;
    Time no_hours, flees_more, cut_off, settles;

    void Read(const Tuning::Section& in)
    {
        in(grade_adds, "grade_adds", 0);
        in(starves_after, "starves_after", 1, 1000);
        in(hungry_reach, "hungry_reach", 0);
        in(starving_reach, "starving_reach", 0);
        in(least_reach, "least_reach", 0, 100000);
        in(farther, "farther", 0, 1000);
        in(graze_chance, "graze_chance", 0, 1000);
        in(roam_chance, "roam_chance", 0, 1000);
        in(wider_hungry, "wider_hungry", 0, 23);
        in(wider_most, "wider_most", 0, 23);
        in(wave_certain, "wave_certain", 1);
        in(way_thins, "way_thins", 0);
        in(lair_weight, "lair_weight", 0);
        in(flight_weight, "flight_weight", 0);
        in(roam_weight, "roam_weight", 0);
        in(body_weight, "body_weight", 0);
        in(prey_weight, "prey_weight", 0);
        in(people_weight, "people_weight", 0);
        in(smells, "smells", 0, 1000);
        in(smells_least, "smells_least");
        in(bodies_looked, "bodies_looked");
        in(calmer, "calmer", 0);
        in(crowd, "crowd");
        in(walls_count, "walls_count", 0);
        in(company_near, "company_near");
        in(named_lair, "named_lair", 0);
        in(lair_near, "lair_near", 1);
        in(overfull_from, "overfull_from");
        in(abroad_chance, "abroad_chance", 0, 1000);
        read_time(in, away_hunting, "away_hunting", hour);
        read_time(in, away_roaming, "away_roaming", minute);
        read_time(in, at_home, "at_home", hour);
        read_time(in, settles, "settles", hour);
        read_time(in, hours_begin, "hours_begin", minute);
        read_time(in, no_hours, "no_hours", hour);
        read_time(in, flees_for, "flees_for", hour);
        read_time(in, flees_more, "flees_more", minute);
        read_time(in, cut_off, "cut_off", hour);
        read_time(in, lies_down, "lies_down", hour);
    }
};
const Tuning::Table<Packs> g_packs{"engine_life_packs"};

struct Births
{
    u32 first_hunger, breeds_from, at_once, fear_many, fear_part;
    Time asked_again;

    void Read(const Tuning::Section& in)
    {
        in(first_hunger, "first_hunger", 0, 1000);
        in(breeds_from, "breeds_from", 1);
        in(at_once, "at_once");
        read_time(in, asked_again, "asked_again", hour);
        in(fear_many, "fear_many");
        in(fear_part, "fear_part", 1);
    }
};
const Tuning::Table<Births> g_births{"engine_life_births"};

struct Driven
{
    Ivector2 away;
    u32 there_part;
    s32 near;

    void Read(const Tuning::Section& in)
    {
        read_time(in, away, "away", hour);
        in(there_part, "there_part", 1);
        in(near, "near", 1);
    }
};
const Tuning::Table<Driven> g_driven{"engine_life_driven"};

[[nodiscard]] const BeastMeasures& measures(const Life& life) { return life.r.measures.beasts; }

// Questions put to the dice of the world.
constexpr u32 asks_place = u32(EventKind::Region) | 0x200;
constexpr u64 asks_rest = 0x66656564ull, asks_quiet = 0x636c65617265ull, asks_wave = 0x77617665ull;

// A pack of a story or of a script stands outside every account.
[[nodiscard]] bool counted(const Company& pack)
{
    return pack.way != Way::Gone && pack.family < Limits::families && pack.count && !(pack.flags & of_no_account);
}

[[nodiscard]] Index level_of(const Life& life, const Company& pack)
{
    if (pack.place < life.m.places.size())
        return life.m.places[pack.place].level;
    return pack.vertex < life.m.vertices.size() ? life.m.vertices[pack.vertex].level : none;
}

[[nodiscard]] Index region_of(const Life& life, const Company& pack)
{
    if (pack.home < life.m.places.size())
        return life.m.places[pack.home].region;
    const Index level = level_of(life, pack);
    return level < life.m.levels.size() ? life.m.levels[level].region : none;
}

[[nodiscard]] Account& account_of(State& s, const u32 families, const Index region, const u8 family)
{
    return s.accounts[size_t(region) * families + family];
}

[[nodiscard]] u32 admitted(const Life& life, const Index place, const u8 family)
{
    return life.s.line(life.r, place, life.communities() + family);
}

// ---- lairs ----------------------------------------------------------------------------------------------------------

// Who lives where, those among them who are still to be born.
struct Nests
{
    xr_vector<u16> packs, kin; // by place: of every family, of the one asked about
};

[[nodiscard]] Nests nests_of(const Life& life, const u8 family)
{
    const size_t places = life.m.places.size();
    Nests nests;
    nests.packs.resize(places);
    nests.kin.resize(places);
    const auto lives = [&](const Index home, const u8 of) {
        if (home >= places || of == none8)
            return;
        ++nests.packs[home];
        if (of == family)
            ++nests.kin[home];
    };
    for (const Company& pack : life.s.companies)
        if (pack.way != Way::Gone)
            lives(pack.home, pack.family);
    for (const Birth& birth : life.s.births)
        lives(birth.place, birth.family);
    return nests;
}

// What was cleared stays clear for a while, each place for one of its own.
[[nodiscard]] bool quiet(const Life& life, const Index place)
{
    const Time cleared = life.s.places[place].cleared;
    if (!cleared)
        return false;
    const Limit& limit = life.r.limit;
    const Time more = limit.cleared_mean > limit.cleared_least ? limit.cleared_mean - limit.cleared_least : 0;
    Dice dice{life.s.seed ^ asks_quiet, place, cleared};
    return since(life.s.now, cleared) < limit.cleared_least + dice.below(2 * more + 1);
}

// Whoever settles there would be shot from the walls.
[[nodiscard]] bool under_walls(const Life& life, const Index place)
{
    return places::in_sight_of_a_base(life, life.m.places[place]);
}

[[nodiscard]] bool has_room(const Life& life, const Nests& nests, const Index place)
{
    // Nowhere where people hold the ground: a camp becomes a lair when it is lost.
    const Place& ground = life.m.places[place];
    const PlaceState& state = life.s.places[place];
    if (!(ground.kinds & Kinds::Lair) || ground.vertex == none || state.owner != none8 ||
        state.flags & (PlaceFlags::Closed | PlaceFlags::Homes))
        return false;
    // The room of a terrain is for those who are there, and some of the packs are always out.
    return nests.packs[place] <= std::max<u32>(ground.room, 1) && place != life.s.player.place && !quiet(life, place) &&
        read::fear(life.s, life.r, place, life.s.now) < measures(life).frightful && !under_walls(life, place);
}

// Whether a family settles there by itself: where the old lines name it, or where the ground is hard enough for it.
[[nodiscard]] bool suits(const Life& life, const Index place, const u8 family)
{
    const Index level = life.m.places[place].level;
    return admitted(life, place, family) ||
        (level < life.m.levels.size() && life.m.levels[level].hardness >= life.r.families[family].least_hardness);
}

// The home of the nearest pack of a family.
[[nodiscard]] Index nearest_nest(const Life& life, const u8 family, const Index place)
{
    Index nest = none;
    u32 least = ~0u;
    for (const Company& pack : life.s.companies)
    {
        if (pack.family != family || !counted(pack) || pack.home >= life.m.places.size() ||
            pack.home == life.s.player.place)
            continue;
        const u32 metres = life.m.metres(pack.home, place);
        if (metres < least || (metres == least && metres != ~0u && pack.home < nest))
        {
            least = metres;
            nest = pack.home;
        }
    }
    return nest;
}

// Where a family comes from of which nobody lives: the hardest ground its lines name, or else any lair there is.
[[nodiscard]] Index wildest(const Life& life, const u8 family, const Index place)
{
    Index origin = place;
    for (const bool named : {true, false})
    {
        s32 hardest = -1;
        for (size_t i = 0; i < life.m.places.size(); ++i)
        {
            const Place& ground = life.m.places[i];
            if (ground.level >= life.m.levels.size() || s32(life.m.levels[ground.level].hardness) <= hardest ||
                Index(i) == place || Index(i) == life.s.player.place || life.m.metres(Index(i), place) == ~0u ||
                !(named ? admitted(life, Index(i), family) > 0 : (ground.kinds & Kinds::Lair) != 0))
                continue;
            hardest = life.m.levels[ground.level].hardness;
            origin = Index(i);
        }
        if (origin != place)
            break;
    }
    return origin;
}

// ---- the account ----------------------------------------------------------------------------------------------------

// What the ground gives a family that is meant for harder regions: less of its room the softer it is.
[[nodiscard]] s64 hard_enough(const Life& life, const Index region, const u8 family, const s64 room)
{
    const u32 least = life.r.families[family].least_hardness;
    u32 hardness = 0;
    for (const Level& level : life.m.levels)
        if (level.region == region)
            hardness = std::max<u32>(hardness, level.hardness);
    return hardness >= least ? room : room * hardness / least;
}

// What the lines of a region admit now, by family, into its accounts.
void count_quotas(Life& life, const Index region)
{
    const u32 families = life.families();
    std::array<u32, Limits::families> quotas{};
    for (size_t i = 0; i < life.m.places.size(); ++i)
        if (life.m.places[i].region == region)
            for (u32 f = 0; f < families; ++f)
                quotas[f] += admitted(life, Index(i), u8(f));
    for (u32 f = 0; f < families; ++f)
        account_of(life.s, families, region, u8(f)).quota = u16(std::min(quotas[f], 0xffffu));
}

// The share of its quotas a family began with, over the world; below nothing when it was not there.
[[nodiscard]] s64 first_share(const Life& life, const u8 family)
{
    s64 packs = 0, room = 0;
    for (size_t region = 0; region < life.s.regions.size(); ++region)
    {
        const Account& account = life.s.accounts[region * life.families() + family];
        packs += account.start;
        room += account.quota_start;
    }
    return packs && room ? packs * whole / room : -1;
}

// The curve is that of the world the players know; a family that began above or below it keeps its own proportion to
// it. Never less than at the start, never more than the quotas.
[[nodiscard]] s32 share_at(const Life& life, const s64 first, const s32 age)
{
    const Curve& room = life.r.zone.curves[Curves::Beasts];
    const s32 began = room(0), present = room(age);
    if (first < 0 || began <= 0)
        return std::clamp(present, 0, whole);
    return s32(std::clamp<s64>(first * present / began, std::min<s64>(first, whole), whole));
}

[[nodiscard]] s32 feeds(const Life& life, const Index region, const u8 family, const s64 first)
{
    const Account& account = life.s.accounts[size_t(region) * life.families() + family];
    s64 packs = s64(account.quota) * share_at(life, first, zone::age(life, region));
    packs = hard_enough(life, region, family, packs * life.s.beasts_option / whole);
    return s32(std::clamp<s64>(packs, 0, most_packs * whole));
}

// The same in whole packs. What is over is one more or none by a draw that is made once for all time: so the sum over
// the world is right, and no pack comes and goes with it.
[[nodiscard]] u32 ceiling(const Life& life, const Index region, const u8 family, const s64 first)
{
    const s32 packs = feeds(life, region, family, first);
    Dice dice{life.s.seed ^ asks_rest, u32(region) * Limits::families + family, 0};
    return u32(packs / whole) + (dice.chance(packs % whole) ? 1 : 0);
}

// Logistic growth in its closed form, thousandths of packs: the same whether the days pass one by one or at once.
[[nodiscard]] s64 grown(const s64 packs, const s64 most, const s32 rate, const Time elapsed)
{
    if (packs <= 0 || packs >= most || rate <= 0)
        return packs;
    constexpr s32 all = 1'000'000;
    const Time half = Time(s64(life::day) * 693 / rate); // ln 2
    const s64 left = fallen(all, elapsed, half);
    return most * packs / (packs + (most - packs) * left / all);
}

// Another pack of a family of a region: where its lines have room, out of the nearest nest of its kind.
bool bear(Life& life, const Index region, const u8 family)
{
    const Nests nests = nests_of(life, family);
    xr_vector<Index> lairs;
    xr_vector<s32> weights;
    for (size_t i = 0; i < life.m.places.size(); ++i)
    {
        const s32 left = s32(admitted(life, Index(i), family)) - s32(nests.kin[i]);
        if (life.m.places[i].region != region || left <= 0 || !has_room(life, nests, Index(i)))
            continue;
        lairs.push_back(Index(i));
        weights.push_back(left);
    }
    Dice dice = life.dice(asks_place, u32(region) * Limits::families + family);
    const u32 drawn = dice.among(weights);
    if (drawn >= lairs.size())
        return false;
    const Index place = lairs[drawn];
    Index from = nearest_nest(life, family, place);
    if (from == none)
        from = wildest(life, family, place);
    const Time now = life.s.now;
    const u32 number = life.intend(intent::Bear{.place = place, .from = from, .family = family, .since = now}).number;
    life.s.births.push_back({.intent = number, .place = place, .from = from, .family = family, .since = now});
    return true;
}

// ---- a pack chooses -------------------------------------------------------------------------------------------------

struct Aim
{
    Index goal = none;
    Urgency urgency = Urgency::Wish;
    Time stays = 0;
    u32 body = 0;      // the entry of the journal about whom it goes to eat
    Index home = none; // a new one
};

// A body by the entry about it: the place it lies at or beside; none when there is no such entry.
[[nodiscard]] Index lies_at(const Life& life, const Entry& entry, const Index level)
{
    if (entry.place < life.m.places.size())
        return entry.place;
    if (entry.vertex >= life.m.vertices.size() || level >= life.m.levels.size())
        return none;
    const Level& ground = life.m.levels[level];
    for (u32 i = 0; i < ground.places; ++i)
    {
        const Index place = Index(ground.first_place + i);
        const Index vertex = life.m.places[place].vertex;
        if (vertex == entry.vertex)
            return place;
        for (const Edge& edge : life.m.ways(entry.vertex))
            if (edge.to == vertex)
                return place;
    }
    return none;
}

[[nodiscard]] u32 people_at(const Life& life, const Index place)
{
    u32 people = 0;
    places::each_at(life.s, life.m, place, [&](Index, const Company& company) {
        if (company.family == none8)
            people += company.count;
    });
    return people;
}

[[nodiscard]] s64 might(const Life& life, const Company& pack)
{
    return s64(pack.count) * life.r.families[pack.family].weight *
        (whole + g_packs->grade_adds * (s32(pack.strength) - 1)) / whole;
}

class Mind
{
    const Life& m_life;
    const Index m_pack;
    const Company& c;
    const Family& m_kind;
    Dice& m_dice;
    const Index m_level;  // of its home: whoever leaves it does so by moving house alone
    const Time m_fasting;
    const s32 m_bold;

    [[nodiscard]] bool feeds_on_something() const { return m_kind.eats || m_kind.carrion || m_kind.people; }
    [[nodiscard]] bool hungry() const { return m_fasting >= m_kind.hungry_after; }
    [[nodiscard]] bool starving() const { return starves(m_life, c, m_life.s.now); }

    // From its lair, and farther with the age of the Zone and with hunger.
    [[nodiscard]] u32 reach() const
    {
        const s64 metres = s64(m_kind.range) * std::max(m_bold, 0) / whole;
        return u32(metres * (starving() ? g_packs->starving_reach : hungry() ? g_packs->hungry_reach : 1));
    }

    [[nodiscard]] u32 far_reach() const { return g_packs->farther * std::max(reach(), g_packs->least_reach); }

    template <typename Function>
    void each_place(const Function& run) const
    {
        if (m_level >= m_life.m.levels.size())
            return;
        const Level& ground = m_life.m.levels[m_level];
        for (u32 i = 0; i < ground.places; ++i)
            if (const Index place = Index(ground.first_place + i);
                m_life.m.places[place].vertex != none && !(m_life.s.places[place].flags & PlaceFlags::Closed))
                run(place, m_life.m.metres(c.home, place));
    }

    // The walls of bases and neutral ground are for the starving alone, a crowd is for nobody.
    [[nodiscard]] bool shuns(const Index place) const
    {
        const u16 kinds = m_life.m.places[place].kinds;
        return ((kinds & (Kinds::Base | Kinds::Neutral)) && !starving()) || people_at(m_life, place) > g_packs->crowd ||
            (place != c.home && !starving() && under_walls(m_life, place));
    }

    // People are prey where the pack is stronger than all of them; the older the Zone, the less so it has to be. Walls
    // count for as many again.
    [[nodiscard]] bool overpowers(const Index place) const
    {
        const u16 kinds = m_life.m.places[place].kinds;
        if (kinds & Kinds::Neutral)
            return starving();
        s64 against = 0;
        places::each_at(m_life.s, m_life.m, place, [&](Index, const Company& company) {
            if (company.family == none8)
                against += companies::strength(m_life, company);
        });
        if (kinds & Kinds::Base)
            against *= g_packs->walls_count;
        return s64(companies::strength(m_life, c)) * std::max(m_bold, whole) >= against * measures(m_life).outmatched;
    }

    [[nodiscard]] Time rest_until_out() const
    {
        const Time now = m_life.s.now;
        const Time begun = now - now % hour;
        for (u32 i = 1; i < 24; ++i)
            if (out(m_life, c, begun + i * hour))
                return since(begun + i * hour, now) + by_minutes(m_dice, g_packs->hours_begin);
        return g_packs->no_hours;
    }

    struct Chances
    {
        xr_vector<Aim> aims;
        xr_vector<s32> weights;
        void add(const Aim& aim, const s64 weight)
        {
            aims.push_back(aim);
            weights.push_back(s32(std::clamp<s64>(weight, 0, 1'000'000)));
        }
    };
    [[nodiscard]] Aim draw(const Chances& chances) const
    {
        const u32 drawn = m_dice.among(chances.weights);
        return drawn < chances.aims.size() ? chances.aims[drawn] : Aim{};
    }
    // The way there makes everything less worth it.
    [[nodiscard]] static s64 thinned(const s64 weight, const u32 metres, const u32 within)
    {
        return weight * within / (s64(within) + g_packs->way_thins * s64(metres) + 1);
    }

public:
    Mind(const Life& life, const Index pack, Dice& dice)
        : m_life(life), m_pack(pack), c(life.s.companies[pack]), m_kind(life.r.families[c.family]), m_dice(dice),
          m_level(c.home < life.m.places.size() ? life.m.places[c.home].level : level_of(life, c)),
          m_fasting(since(life.s.now, c.hungry)), m_bold(zone::curve(life, Curves::Boldness))
    {
    }

    [[nodiscard]] bool homeless() const
    {
        return c.home >= m_life.m.places.size() || m_life.m.places[c.home].vertex == none ||
            m_life.s.places[c.home].flags & PlaceFlags::Closed;
    }

    // The nearest lair on a level that has room; `cleared`: one that fell empty and nobody has settled yet.
    [[nodiscard]] Aim house(const Index level, const bool cleared) const
    {
        Aim aim;
        if (level >= m_life.m.levels.size())
            return aim;
        const Nests nests = nests_of(m_life, c.family);
        const Level& ground = m_life.m.levels[level];
        const Index from = c.place < m_life.m.places.size() ? c.place : c.home;
        s64 best = 0;
        for (u32 i = 0; i < ground.places; ++i)
        {
            const Index place = Index(ground.first_place + i);
            if (place == c.home || !has_room(m_life, nests, place) || !suits(m_life, place, c.family) ||
                people_at(m_life, place) > g_packs->company_near ||
                (cleared && (!m_life.s.places[place].cleared || nests.packs[place])))
                continue;
            const u32 metres = from < m_life.m.places.size() ? m_life.m.metres(from, place) : 0;
            if (metres == ~0u)
                continue;
            const bool named = admitted(m_life, place, c.family) > nests.kin[place];
            const s64 weight = (named ? g_packs->named_lair : 1) * s64(1'000'000) / (g_packs->lair_near + s64(metres));
            if (weight <= best)
                continue;
            best = weight;
            aim = {.goal = place, .urgency = Urgency::Need, .stays = g_packs->settles, .home = place};
        }
        return aim;
    }

    // One level outwards, by a passage: after an emission, or when a nest has more than its ground feeds.
    [[nodiscard]] Aim abroad() const
    {
        const Index here = level_of(m_life, c);
        if (!m_kind.migrates || m_kind.holds_ground || here >= m_life.m.levels.size())
            return {};
        xr_vector<Index> beyond;
        for (size_t i = 0; i < m_life.m.vertices.size(); ++i)
        {
            if (m_life.m.vertices[i].level != here)
                continue;
            for (const Edge& edge : m_life.m.ways(Index(i)))
            {
                const Index there = edge.to < m_life.m.vertices.size() ? m_life.m.vertices[edge.to].level : none;
                if (there != here && there < m_life.m.levels.size() &&
                    m_life.m.levels[there].from_centre > m_life.m.levels[here].from_centre &&
                    std::ranges::find(beyond, there) == beyond.end())
                    beyond.push_back(there);
            }
        }
        std::ranges::sort(beyond);
        for (size_t left = beyond.size(); left; --left)
        {
            const u32 drawn = m_dice.below(u32(left));
            if (const Aim aim = house(beyond[drawn], false); aim.goal != none)
                return aim;
            beyond.erase(beyond.begin() + drawn);
        }
        return {};
    }

    [[nodiscard]] bool overfull() const
    {
        const Index region = region_of(m_life, c);
        if (!m_kind.migrates || m_kind.holds_ground || region >= m_life.s.regions.size())
            return false;
        u32 packs = 0;
        for (const Company& other : m_life.s.companies)
            if (other.family == c.family && counted(other) && region_of(m_life, other) == region)
                ++packs;
        if (packs < g_packs->overfull_from || packs * whole <= u32(fed(m_life, region, c.family)) + whole)
            return false;
        const Nests nests = nests_of(m_life, c.family);
        return nests.kin[c.home] > std::max(admitted(m_life, c.home, c.family), 1u);
    }

    // Away from what frightened it, where it is quiet; home when that is quiet enough.
    [[nodiscard]] Aim flight() const
    {
        const Time now = m_life.s.now;
        const s32 fear = read::fear(m_life.s, m_life.r, c.home, now);
        const Time stays = std::clamp<Time>(since(c.afraid, now), g_packs->flees_for.x, g_packs->flees_for.y) +
            m_dice.below(g_packs->flees_more / minute) * minute;
        if (fear < measures(m_life).frightful || m_kind.holds_ground)
            return {.goal = c.home, .urgency = Urgency::Danger, .stays = stays};
        Chances chances;
        const u32 within = far_reach();
        each_place([&](const Index place, const u32 metres) {
            const s32 there = read::fear(m_life.s, m_life.r, place, now);
            if (place == c.home || metres > within || there * g_packs->calmer > fear || shuns(place))
                return;
            const bool lair = (m_life.m.places[place].kinds & Kinds::Lair) != 0;
            chances.add({.goal = place, .urgency = Urgency::Danger, .stays = stays},
                thinned((lair ? g_packs->lair_weight : g_packs->flight_weight) * (whole - there) / whole, metres,
                    within));
        });
        return draw(chances);
    }

    [[nodiscard]] Aim hunt() const
    {
        const State& s = m_life.s;
        const u32 within = reach();
        const Time stays = by_minutes(m_dice, g_packs->away_hunting);
        Chances chances;
        if (m_kind.carrion)
        {
            const u32 smells = std::max(g_packs->smells * within, g_packs->smells_least);
            u32 seen = 0;
            for (size_t i = s.journal.size(); i-- && seen < g_packs->bodies_looked; ++seen)
            {
                const Entry& entry = s.journal[i];
                if (since(s.now, entry.time) > m_life.r.limit.body_lies)
                    break;
                if (entry.kind != EntryKind::Killed && entry.kind != EntryKind::Lost && entry.kind != EntryKind::Hunted)
                    continue;
                const Index place = lies_at(m_life, entry, m_level);
                if (place == none || place == c.place || place == c.came_from ||
                    m_life.m.places[place].level != m_level || shuns(place))
                    continue;
                if (const u32 metres = m_life.m.metres(c.home, place); metres <= smells)
                    chances.add({.goal = place, .urgency = Urgency::Need, .stays = stays, .body = entry.number},
                        thinned(g_packs->body_weight, metres, smells));
            }
        }
        if (m_kind.holds_ground)
            return draw(chances);
        const s64 own = might(m_life, c);
        for (size_t i = 0; i < s.companies.size(); ++i)
        {
            const Company& other = s.companies[i];
            if (Index(i) == m_pack || other.way != Way::Stays || other.place >= m_life.m.places.size() ||
                other.place == c.place || !other.count || other.flags & (Flags::Protected | Flags::Player) ||
                m_life.m.places[other.place].level != m_level)
                continue;
            const u32 metres = m_life.m.metres(c.home, other.place);
            if (metres > within)
                continue;
            if (other.family < m_life.families())
            {
                if ((m_kind.eats >> other.family & 1) && might(m_life, other) <= own && !shuns(other.place) &&
                    !last_nest(m_life, other.home))
                    chances.add({.goal = other.place, .urgency = Urgency::Need, .stays = stays},
                        thinned(g_packs->prey_weight, metres, within));
            }
            // A man alone before a company.
            else if (m_kind.people && other.family == none8 && overpowers(other.place))
                chances.add({.goal = other.place, .urgency = Urgency::Need, .stays = stays},
                    thinned(g_packs->people_weight * (whole + m_kind.courage) / whole / std::max<u32>(other.count, 1),
                        metres, within));
        }
        return draw(chances);
    }

    // Round its lair, away from people.
    [[nodiscard]] Aim roam() const
    {
        if (m_kind.holds_ground)
            return {};
        Chances chances;
        const u32 within = reach();
        const Time stays = by_minutes(m_dice, g_packs->away_roaming);
        each_place([&](const Index place, const u32 metres) {
            if (place == c.place || metres > within || shuns(place) || people_at(m_life, place) ||
                read::fear(m_life.s, m_life.r, place, m_life.s.now) >= measures(m_life).frightful)
                return;
            const bool lair = (m_life.m.places[place].kinds & Kinds::Lair) != 0;
            chances.add({.goal = place, .urgency = hungry() ? Urgency::Need : Urgency::Wish, .stays = stays},
                thinned(lair ? g_packs->lair_weight : g_packs->roam_weight, metres, within));
        });
        return draw(chances);
    }

    [[nodiscard]] Aim choose(bool& grazed) const
    {
        const Time now = m_life.s.now;
        if (homeless())
        {
            if (const Aim aim = house(m_level, false); aim.goal != none)
                return aim;
            return abroad();
        }
        if (c.afraid > now)
            if (const Aim aim = flight(); aim.goal != none)
                return aim;
        if (!m_kind.holds_ground && under_walls(m_life, c.home))
            if (const Aim aim = house(m_level, false); aim.goal != none)
                return aim;
        if (m_dice.chance(g_packs->abroad_chance) && overfull())
            if (const Aim aim = abroad(); aim.goal != none)
                return aim;
        if (out(m_life, c, now))
        {
            if (hungry() && feeds_on_something())
            {
                if (const Aim aim = hunt(); aim.goal != none)
                    return aim;
                // The hungriest go where a lair stands empty.
                if (!m_kind.holds_ground)
                    if (const Aim aim = house(m_level, true); aim.goal != none &&
                        m_life.m.metres(c.home, aim.goal) <= far_reach())
                        return aim;
            }
            // Whoever lives on roots finds them on the way; a starving hunter, now and then, what no account holds.
            grazed = m_kind.prey || !feeds_on_something() || (starving() && m_dice.chance(g_packs->graze_chance));
            if (hungry() || m_dice.chance(g_packs->roam_chance))
                if (const Aim aim = roam(); aim.goal != none)
                    return aim;
            return {.goal = c.home, .stays = by_minutes(m_dice, g_packs->at_home)};
        }
        return {.goal = c.home, .stays = rest_until_out()};
    }
};

[[nodiscard]] bool reachable(const Life& life, const Index pack, const Index goal)
{
    const Company& c = life.s.companies[pack];
    if (goal >= life.m.places.size() || life.m.places[goal].vertex == none)
        return false;
    if (c.place < life.m.places.size())
        return c.place == goal || life.m.metres(c.place, goal) != ~0u;
    Route probe;
    return c.vertex != none && roads::route(life, pack, life.m.places[goal].vertex, probe);
}

// Nowhere to go: it lies at the point of its ground where it is.
void lie_down(Life& life, const Index pack, const Time until)
{
    const Company& c = life.s.companies[pack];
    if (c.place < life.m.places.size())
    {
        companies::set_out(life, pack, c.place, none8, Urgency::Wish, since(until, life.s.now));
        return;
    }
    companies::rest(life, pack, until);
}

void send(Life& life, const Index pack, const Aim& aim)
{
    const u32 key = life.s.companies[pack].key;
    if (aim.home != none)
        life.s.companies[pack].home = aim.home;
    companies::set_out(life, pack, aim.goal, none8, aim.urgency, std::max<Time>(aim.stays, minute));
    if (Company& c = life.s.companies[pack];
        c.key == key && c.way != Way::Gone && (c.goal == aim.goal || c.place == aim.goal))
        c.purpose = aim.body;
}

// The first night in a lair that had been cleared.
void moved_in(Life& life, const Index pack)
{
    const Company& c = life.s.companies[pack];
    if (c.place >= life.s.places.size() || c.place != c.home || !life.s.places[c.place].cleared)
        return;
    life.s.places[c.place].cleared = 0;
    journal::write(life, {.kind = EntryKind::NestSettled, .cause = Cause::Beast, .weight = g_weights->nest_settled,
        .place = c.place, .vertex = c.vertex, .about = c.family, .flags = EntryFlags::Beasts, .amount = c.count});
}

// The levels a wave goes through, two at most: one by the number of packs that lived there at the start, and one that
// lies outwards of it. Every level is asked at another minute and has the same answer.
[[nodiscard]] std::array<Index, 2> flooded(const Life& life, const u32 hazard, const Time event)
{
    const Map& m = life.m;
    xr_vector<s32> weights(m.levels.size());
    for (size_t i = 0; i < m.levels.size(); ++i)
        if (m.levels[i].region < life.s.regions.size() && m.levels[i].places)
            for (u32 f = 0; f < life.families(); ++f)
                weights[i] += life.s.accounts[size_t(m.levels[i].region) * life.families() + f].start;
    Dice dice{life.s.seed ^ asks_wave, hazard, event};
    std::array<Index, 2> levels{none, none};
    const u32 first = dice.among(weights);
    if (first >= weights.size())
        return levels;
    levels[0] = Index(first);
    std::ranges::fill(weights, 0);
    for (size_t i = 0; i < m.vertices.size(); ++i)
    {
        if (m.vertices[i].level != levels[0])
            continue;
        for (const Edge& edge : m.ways(Index(i)))
        {
            const Index there = edge.to < m.vertices.size() ? m.vertices[edge.to].level : none;
            if (there < m.levels.size() && m.levels[there].from_centre > m.levels[first].from_centre)
                weights[there] = 1;
        }
    }
    if (const u32 second = dice.among(weights); second < weights.size())
        levels[1] = Index(second);
    return levels;
}
} // namespace

// ---- numbers --------------------------------------------------------------------------------------------------------

s32 fed(const Life& life, const Index region, const u8 family)
{
    if (region >= life.s.regions.size() || family >= life.families())
        return 0;
    return feeds(life, region, family, first_share(life, family));
}

bool last_nest(const Life& life, const Index place)
{
    u64 here = 0, elsewhere = 0;
    for (const Company& pack : life.s.companies)
        if (counted(pack))
            (pack.home == place ? here : elsewhere) |= u64(1) << pack.family;
    return (here & ~elsewhere) != 0;
}

void compose(Life& life)
{
    State& s = life.s;
    const u32 families = life.families();
    std::ranges::fill(s.accounts, Account{});
    for (Company& pack : s.companies)
    {
        if (pack.way == Way::Gone || pack.family >= families)
            continue;
        const Time hungry_after = life.r.families[pack.family].hungry_after;
        if (!pack.hungry)
            pack.hungry = s.now - std::min(s.now, life.dice(pack).below(hungry_after * g_births->first_hunger / 2));
        const Index region = region_of(life, pack);
        if (!counted(pack) || region >= s.regions.size())
            continue;
        Account& account = account_of(s, families, region, pack.family);
        ++account.alive;
        ++account.start;
    }

    // Whoever is alive now is the start: the room of today is set back to the first day by the curve and to the whole
    // by the option, so that the share a family began with comes out of both whatever they are (LIFE.md, 15).
    const Curve& room = life.r.zone.curves[Curves::Beasts];
    const s32 began = room(0), present = room(zone::age(life));
    for (size_t region = 0; region < s.regions.size(); ++region)
    {
        count_quotas(life, Index(region));
        for (u32 f = 0; f < families; ++f)
        {
            Account& account = account_of(s, families, Index(region), u8(f));
            const s64 option = s.beasts_option > 0 ? s.beasts_option : whole;
            const s64 ground = hard_enough(life, Index(region), u8(f), account.quota * option) / whole;
            account.quota_start = u32(began > 0 && present > 0 ? ground * present / began : ground);
            account.settled = s.now;
        }
    }
}

void day(Life& life, const Index region)
{
    State& s = life.s;
    life.at(s.now + life::day, EventKind::Region, region);
    if (region >= s.regions.size())
        return;

    // Posts that are held keep a region behind its neighbours, posts that were given up let it slip.
    const places::Held posts = places::held(life, region);
    zone::mark(life, region, (s32(s.regions[region].outposts_start) - s32(posts.outposts)) * life.r.zone.outpost_day);

    const u32 families = life.families();
    std::array<u32, Limits::families> alive{}, coming{}, world{};
    for (const Company& pack : s.companies)
    {
        if (!counted(pack) || pack.family >= families)
            continue;
        ++world[pack.family];
        if (region_of(life, pack) == region)
            ++alive[pack.family];
    }
    for (const Birth& birth : s.births)
    {
        if (birth.family >= families)
            continue;
        ++world[birth.family];
        if (birth.place < life.m.places.size() && life.m.places[birth.place].region == region)
            ++coming[birth.family];
    }

    count_quotas(life, region);
    for (u32 f = 0; f < families; ++f)
    {
        const u8 family = u8(f);
        const Family& kind = life.r.families[f];
        Account& account = account_of(s, families, region, family);
        account.alive = u16(std::min(alive[f], 0xffffu));
        const Time elapsed = since(s.now, account.settled);
        account.settled = s.now;

        const s64 first = first_share(life, family);
        const s64 most = s64(ceiling(life, region, family, first)) * whole;
        const s64 had = s64(alive[f] + coming[f]) * whole;
        if (had >= most)
        {
            account.due = 0;
            continue;
        }
        // Where nobody lives the first come out of the neighbourhood, so half of the room counts as if it bred.
        const s64 breeds = std::clamp<s64>(had + std::max(account.due, 0), most / g_births->breeds_from, most);
        const s64 more = grown(breeds, most + whole / 2, kind.growth, elapsed) - breeds;
        account.due = s32(std::min(std::max(account.due, 0) + more, most - had));

        if (account.due < whole)
            continue;
        if (kind.rare)
        {
            // One in a while in the whole Zone, and never two at once.
            Time last = 0;
            for (size_t i = 0; i < s.regions.size(); ++i)
                last = std::max(last, account_of(s, families, Index(i), family).born);
            if ((last && since(s.now, last) < measures(life).between_rare) ||
                std::ranges::find(s.births, family, &Birth::family) != s.births.end())
                continue;
        }
        s64 room = 0;
        for (size_t i = 0; i < s.regions.size(); ++i)
            room += feeds(life, Index(i), family, first);
        const u32 at_once = kind.rare ? 1 : g_births->at_once;
        for (u32 asked = 0; asked < at_once && account.due >= whole && s64(world[f] + asked) * whole < room; ++asked)
        {
            if (!bear(life, region, family))
                break;
            account.due -= whole;
            account.born = s.now;
        }
    }

    // What the terrains admit is known to scripts alone: their answers are there for the next day.
    for (size_t i = 0; i < life.m.places.size(); ++i)
    {
        if (life.m.places[i].region != region ||
            (s.places[i].asked && since(s.now, s.places[i].asked) < g_births->asked_again))
            continue;
        s.places[i].asked = s.now;
        life.intend(intent::AskLines{Index(i)});
    }
}

void born(Life& life, const Index pack)
{
    State& s = life.s;
    if (pack >= s.companies.size() || s.companies[pack].family >= life.families())
        return;
    Company& c = s.companies[pack];
    const Family& kind = life.r.families[c.family];
    c.hungry = s.now - std::min(s.now, life.dice(c).below(kind.hungry_after));
    if (c.home >= life.m.places.size())
        c.home = c.goal < life.m.places.size() ? c.goal : c.place;
    const Index region = region_of(life, c);
    if (!counted(c) || region >= s.regions.size())
        return;
    Account& account = account_of(s, life.families(), region, c.family);
    if (account.alive != 0xffff)
        ++account.alive;
    // Its lair was cleared while it was on its way: it looks for another.
    if (c.home < s.places.size() && quiet(life, c.home))
    {
        c.home = none;
        return;
    }
    // The rare ones are known by a trace before anybody meets them: they have a long way to where they will live.
    if (!kind.rare)
        return;
    account.born = s.now;
    if (c.home < s.places.size())
        s.places[c.home].cleared = 0;
    journal::write(life, {.kind = EntryKind::NestSettled, .cause = Cause::Beast, .weight = g_weights->nest_settled_rare,
        .place = c.home, .vertex = c.vertex, .about = c.family, .flags = EntryFlags::Beasts, .amount = c.count});
}

void died(Life& life, const Index pack, const fact::Died& what, const Eyes* const eyes)
{
    State& s = life.s;
    if (pack >= s.companies.size() || s.companies[pack].way == Way::Gone || s.companies[pack].family >= life.families())
        return;
    const Company was = s.companies[pack];
    const Index hunter = what.killer && what.killer != 0xffff ? s.person_of(what.killer) : none;
    const Serial by = !what.killer ? the_player : hunter != none ? s.people[hunter].serial : nobody;
    if (hunter != none && s.pasts[hunter].beasts != 0xffff)
        ++s.pasts[hunter].beasts;

    // Whoever is left keeps away from there.
    const Time fright = measures(life).fright;
    s.companies[pack].afraid = std::max(s.companies[pack].afraid,
        s.now + (was.count > g_births->fear_many ? fright / g_births->fear_part : fright));
    if (was.count)
        companies::count(life, pack, was.count - 1u);
    if (was.count > 1)
        return;

    const bool ours = !(was.flags & of_no_account);
    const Index region = region_of(life, was);
    if (ours && region < s.regions.size())
        if (Account& account = account_of(s, life.families(), region, was.family); account.alive)
            --account.alive;
    if (by != nobody)
        journal::write(life, {.kind = EntryKind::Hunted, .cause = by == the_player ? Cause::Player : Cause::Person,
            .weight = g_weights->hunted, .place = what.place,
            .vertex = what.vertex == none ? was.vertex : what.vertex, .who = by, .about = was.family,
            .flags = u8(EntryFlags::Beasts | (what.seen ? EntryFlags::Seen : 0)), .amount = 1, .eyes = eyes});
    if (ours)
        nest_destroyed(life, was.home, was.family, by);
}

void nest_destroyed(Life& life, const Index place, const u8 family, const Serial by)
{
    State& s = life.s;
    if (place >= s.places.size() || family >= life.families())
        return;
    // One nest dies once, however many tell of it; and a nest is dead when the last who lived there is.
    if (s.places[place].cleared && since(s.now, s.places[place].cleared) < life.r.limit.cleared_least)
        return;
    if (std::ranges::any_of(s.companies, [&](const Company& pack) { return counted(pack) && pack.home == place; }))
        return;
    s.places[place].cleared = std::max<Time>(s.now, 1);
    zone::mark(life, life.m.places[place].region, life.r.zone.nest_destroyed);
    journal::write(life, {.kind = EntryKind::NestCleared,
        .cause = by == the_player ? Cause::Player : by != nobody ? Cause::Person : Cause::Unknown,
        .weight = g_weights->nest_cleared, .place = place, .vertex = life.m.places[place].vertex, .who = by,
        .about = family, .flags = EntryFlags::Beasts});
}

// ---- the day of a pack ----------------------------------------------------------------------------------------------

bool starves(const Life& life, const Company& pack, const Time at)
{
    return since(at, pack.hungry) >= g_packs->starves_after * life.r.families[pack.family].hungry_after;
}

bool out(const Life& life, const Company& pack, const Time at)
{
    if (pack.family >= life.families())
        return true;
    const Family& kind = life.r.families[pack.family];
    const bool eats = kind.eats || kind.carrion || kind.people;
    const Time fasting = eats ? since(at, pack.hungry) : 0;
    if (eats && starves(life, pack, at))
        return true;
    // Its hours grow at both ends with the age of the Zone, and with hunger.
    const u32 hours = kind.hours & 0xffffff;
    s32 wider = s32(std::popcount(hours)) * (zone::curve(life, Curves::Boldness) - whole) / (2 * whole);
    if (fasting >= kind.hungry_after)
        wider += g_packs->wider_hungry;
    wider = std::clamp(wider, 0, g_packs->wider_most);
    const s32 now = s32(hour_of(at));
    for (s32 i = -wider; i <= wider; ++i)
        if (hours >> ((now + i + 24) % 24) & 1)
            return true;
    return false;
}

void ate(Life& life, const Index pack)
{
    if (pack < life.s.companies.size() && life.s.companies[pack].family != none8)
        life.s.companies[pack].hungry = life.s.now;
}

void next(Life& life, const Index pack)
{
    State& s = life.s;
    if (pack >= s.companies.size())
        return;
    {
        const Company& c = s.companies[pack];
        if (c.way == Way::Gone || c.family >= life.families() || !c.count || c.flags & Flags::Held)
            return;
        // What it went to a body for it has had by now.
        if (c.purpose)
        {
            const Entry* body = s.entry(c.purpose);
            const Index place = body ? lies_at(life, *body, level_of(life, c)) : c.place;
            if (place != none && (place == c.place || place == c.came_from))
                ate(life, pack);
            s.companies[pack].purpose = 0;
        }
        s.companies[pack].hazard = none8;
    }
    moved_in(life, pack);

    // Whoever is where he cannot get away from, or has no home he could reach, stays where he is.
    Dice dice = life.dice(s.companies[pack]);
    bool grazed = false;
    Aim aim = Mind(life, pack, dice).choose(grazed);
    if (!reachable(life, pack, aim.goal))
        aim = {.goal = s.companies[pack].home, .stays = g_packs->cut_off};
    if (grazed)
        ate(life, pack);
    if (reachable(life, pack, aim.goal))
        send(life, pack, aim);
    else
        lie_down(life, pack, s.now + by_minutes(dice, g_packs->lies_down));
}

// ---- after an emission ----------------------------------------------------------------------------------------------

// Whose ground the wave of a level leads over: nobody's in a young Zone, somebody's in an old one. It passes by neutral
// ground and wherever the player is.
[[nodiscard]] Index in_its_way(const Life& life, const Index level, Dice& dice)
{
    if (!dice.chance(std::clamp(zone::curve(life, Curves::Wave) * whole / g_packs->wave_certain, 0, whole)))
        return none;
    xr_vector<Index> held;
    const Level& ground = life.m.levels[level];
    for (u32 i = 0; i < ground.places; ++i)
    {
        const Index place = Index(ground.first_place + i);
        const PlaceState& state = life.s.places[place];
        if (state.owner < life.communities() && !life.r.communities[state.owner].spared && place != life.s.player.place &&
            life.m.places[place].vertex != none && !(life.m.places[place].kinds & Kinds::Neutral) &&
            !(state.flags & PlaceFlags::Closed))
            held.push_back(place);
    }
    return held.empty() ? none : held[dice.below(u32(held.size()))];
}

void wave(Life& life, const Index level, const u8 number)
{
    State& s = life.s;
    if (level >= life.m.levels.size() || number >= life.r.hazards.size())
        return;
    const Hazard& hazard = life.r.hazards[number];
    const Time event = number < s.hazards.size() ? s.hazards[number].hour : s.now;
    const std::array<Index, 2> levels = flooded(life, number, event);
    const bool in_wave = level == levels[0] || level == levels[1];

    xr_vector<Index> packs;
    for (size_t i = 0; i < s.companies.size(); ++i)
    {
        const Company& c = s.companies[i];
        if (counted(c) && c.family < life.families() && c.way != Way::Fights && !(c.flags & Flags::Foreign) &&
            c.home < life.m.places.size() && level_of(life, c) == level && !life.r.families[c.family].holds_ground)
            packs.push_back(Index(i));
    }

    // One or two leave for good, a level outwards.
    u32 leave = 0;
    if (in_wave && hazard.migrating > 0)
    {
        const u32 all = u32(hazard.migrating);
        leave = levels[1] == none ? all : level == levels[0] ? all - all / 2 : all / 2;
    }
    Dice draws = life.dice(u32(EventKind::HazardAt) | 0x200, u32(number) << 16 | level);
    while (leave && !packs.empty())
    {
        const u32 drawn = draws.below(u32(packs.size()));
        const Index pack = packs[drawn];
        packs.erase(packs.begin() + drawn);
        if (!counted(s.companies[pack]))
            continue;
        Dice dice = life.dice(s.companies[pack]);
        const Aim aim = Mind(life, pack, dice).abroad();
        if (!reachable(life, pack, aim.goal))
            continue;
        --leave;
        send(life, pack, aim);
    }

    // The others are driven from their lairs for some hours; where the wave goes they cross the whole level, all
    // together upon whoever is in its way.
    u32 driven = 0;
    const Index target = in_wave ? in_its_way(life, level, draws) : none;
    const u32 least = in_wave ? 1 + u32(std::max(zone::curve(life, Curves::Wave), 0)) / whole : 0;
    for (const Index pack : packs)
    {
        // (One that was driven before it may have met it on its way.)
        if (!counted(s.companies[pack]) || s.companies[pack].way == Way::Fights)
            continue;
        Dice dice = life.dice(s.companies[pack]);
        if (driven >= least && !dice.chance(hazard.driven))
            continue;
        const Time away = by_minutes(dice, g_driven->away);
        if (target != none && driven < least && reachable(life, pack, target))
        {
            ++driven;
            s.companies[pack].hazard = number;
            send(life, pack, {.goal = target, .urgency = Urgency::Danger, .stays = away / g_driven->there_part});
            continue;
        }
        const Company c = s.companies[pack];
        const Level& ground = life.m.levels[level];
        xr_vector<Index> goals;
        xr_vector<s32> weights;
        for (u32 i = 0; i < ground.places; ++i)
        {
            const Index place = Index(ground.first_place + i);
            const u32 metres = life.m.metres(c.home, place);
            if (place == c.home || metres == ~0u || s.places[place].owner != none8 || place == s.player.place ||
                life.m.places[place].kinds & Kinds::Neutral || s.places[place].flags & PlaceFlags::Closed ||
                under_walls(life, place))
                continue;
            const s32 away_from = s32(std::min(metres, 100'000u));
            goals.push_back(place);
            weights.push_back(in_wave ? away_from + 1 : 1'000'000 / (g_driven->near + away_from));
        }
        const u32 drawn = dice.among(weights);
        if (drawn >= goals.size() || !reachable(life, pack, goals[drawn]))
            continue;
        ++driven;
        s.companies[pack].afraid = std::max(s.companies[pack].afraid, s.now + away);
        send(life, pack, {.goal = goals[drawn], .urgency = Urgency::Danger, .stays = away / g_driven->there_part});
    }
    if (in_wave && driven)
        life.intend(intent::Wave{.packs = u8(std::min(driven, 0xffu)), .level = level});
}
} // namespace life::beasts
