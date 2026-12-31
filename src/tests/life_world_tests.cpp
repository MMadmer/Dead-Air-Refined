// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The balance of the life in numbers (docs/dead-air/LIFE.md, 17): a world lives 120 days at each speed
// of the degradation and with each number of people, and what it was like is held against the limits below. The
// whole table, over a world that the game has written to a file or over the invented one:
//   GrizzlyTests --as life_table <days> <seeds> [<file>]
#include "xrCore/xrCore.h"

#include "life_worlds.h"

#include "xrLife/Names.h"

#include <cmath>
#include <limits>
#include <numeric>
#include <optional>
#include <unordered_map>

namespace
{
using namespace worlds;

// ---- the table ------------------------------------------------------------------------------------------------------

enum class Of : size_t
{
    Sight, Rooted, SameAgain, HeldAfter, HeldSoonest, OnFoot, Contacts, InCombat, Silence, Acts, FarFound, MetAgain,
    MetChanged, Unserved, TakenByOthers, OffersSaid, FactionsGone, LargestShare, OwnerChanges, BackSoon, AtEntrance,
    BirthsOutside, BelowZero, PeopleOff, PacksOff, PeopleDrift, PacksDrift, PeopleByAge, PacksByAge, Grown,
    Occupations, DayAgainstNight, MostCommon, NoReason, AirTrue, AirRepeated, AirHasty, AirMatters, AirStories, Unseen,
    Thread, Arrival, OutsideFrame, NeutralBroken, Count
};

constexpr double uncounted = std::numeric_limits<double>::quiet_NaN(); // the game alone can count it
constexpr double no_limit = std::numeric_limits<double>::infinity();

struct Counter
{
    Of of;
    u32 number; // of what it belongs to, as docs/dead-air/TEST_RECORD.md numbers it
    pcstr text;
    double least, most;
};
constexpr Counter table[]{
    {Of::Sight, 1, "creatures that appear in sight or nearer than 150 m", 0, 0},
    {Of::Rooted, 2, "people met with a source, a goal and earlier places, %", 99, 100},
    {Of::SameAgain, 3, "of 20 loads of one second, those that went on otherwise", 0, 0},
    {Of::HeldAfter, 4, "days until a cleared place is held again, median", 1, no_limit},
    {Of::HeldSoonest, 4, "hours until beasts are back in a cleared place, the least", 6, no_limit},
    {Of::OnFoot, 4, "newcomers of cleared places who came on foot, %", 100, 100},
    {Of::Contacts, 5, "minutes between contacts", 5, 12},
    {Of::InCombat, 5, "the way spent in combat, %", 10, 25},
    {Of::Silence, 5, "minutes of the longest silence", 0, 10},
    {Of::Acts, 6, "what passes between others on the level, an hour of play", 0.1, 5},
    {Of::FarFound, 7, "far fights whose trace is found within a day, %", 80, 100},
    {Of::MetAgain, 8, "known people met again, in a day of the game", 0.5, no_limit},
    {Of::MetChanged, 8, "of these changed since, %", 3, 100},
    {Of::Unserved, 9, "days without a service whose substitute is named, the most", 0, 2},
    {Of::TakenByOthers, 10, "tasks of the player ended by others", 0, 0},
    {Of::OffersSaid, 10, "offers gone with a word, %", 100, 100},
    {Of::FactionsGone, 11, "factions without anybody alive, the most on one day", 0, 0},
    {Of::LargestShare, 11, "places held by one faction, % at the most", 0, 40},
    {Of::OwnerChanges, 11, "changes of owner in ten days, those to beasts apart", 3, 35},
    {Of::BackSoon, 12, "places another has taken and lost again in two days, %", 0, 5},
    {Of::AtEntrance, 13, "time with more than six mutants at the entrance of a base, %", 0, 6},
    {Of::BirthsOutside, 14, "births outside an account", 0, 0},
    {Of::BelowZero, 14, "counters below zero", 0, 0},
    {Of::PeopleOff, 15, "people off the curve, % at the most", 0, 20},
    {Of::PacksOff, 15, "mutants off the curve, % at the most", 0, 35},
    {Of::PeopleDrift, 15, "drift of people in 100 days at speed 0, %", 0, 15},
    {Of::PacksDrift, 15, "drift of mutants in 100 days at speed 0, %", 0, 10},
    {Of::PeopleByAge, 16, "people of one age at speeds 1 and 1/2, % apart", 0, 10},
    {Of::PacksByAge, 16, "mutants of one age at speeds 1 and 1/2, % apart", 0, 10},
    {Of::Grown, 17, "objects more than the curve has added since day 30, %", -no_limit, 15},
    {Of::Occupations, 18, "occupations in the fullest base at one time", 5, no_limit},
    {Of::DayAgainstNight, 18, "acts of the day that are none of the night, %", 30, 100},
    {Of::MostCommon, 18, "the most common act among those awake, %", 0, 40},
    {Of::NoReason, 19, "journeys without a reason", 0, 0},
    {Of::AirTrue, 20, "lines of the air by somebody alive and of what has happened, %", 100, 100},
    {Of::AirRepeated, 20, "things that happened begun to be told twice", 0, 0},
    {Of::AirHasty, 20, "things that happened told before the teller has come to himself", 0, 0},
    {Of::AirMatters, 20, "what goes on, begun over the air in a day, the most", 0, 12},
    {Of::AirStories, 20, "stories nothing caused, begun in a day, the most", 0, 10},
    {Of::Unseen, 21, "attacks on the player nobody saw, heard or reported", 0, 0},
    {Of::Thread, 22, "milliseconds of the primary thread, 99 frames of 100", 0, 0.3},
    {Of::Arrival, 22, "arrival at the fullest base against the median frame", 0, 1.5},
    {Of::OutsideFrame, 23, "acts, routes, meetings and changes outside the frame", 0, 0},
    {Of::NeutralBroken, 24, "people killed or robbed by people on neutral ground", 0, 0},
};
constexpr bool in_place = [] {
    for (size_t i = 0; i < std::size(table); ++i)
        if (size_t(table[i].of) != i)
            return false;
    return std::size(table) == size_t(Of::Count);
}();
static_assert(in_place);

constexpr Time window = 10 * day;
struct Window // ten days, a sample a day
{
    double people = 0, wanted = 0; // and what the curve leaves of the start
    double packs = 0, fed = 0;
    double objects = 0;
    u32 days = 0;
};

struct Happened // on a day of the whole Zone
{
    double entries[std::size(life::names::entries)]{};
    double by_people = 0, by_beasts = 0, by_hazards = 0, by_fields = 0, otherwise = 0; // people who died
    double packs = 0;                                                                  // gone, of whatever cause
    std::map<Index, double> crowded; // bases: the share of the time with a crowd of beasts at the entrance, %
    std::map<xr_string, u32> told;   // stories: how often one has begun in all these days
    u32 mourned = 0, wondered = 0;   // of them: a word for the death of somebody in it, one for his silence
};

struct Side // a community on the last day
{
    double start = 0, there = 0, wanted = 0, places = 0;
    double free[4]{}; // by Freedom
};

struct Breed // a family on the last day, in packs
{
    double there = 0, fed = 0, admitted = 0;
};

struct Counters
{
    double values[size_t(Of::Count)];
    Happened happened;
    std::vector<Side> sides;
    std::vector<Breed> breeds;
    std::vector<Window> windows;
    u32 changes = 0, back = 0;
    double size = 1;   // of the ground against that of the game, for what is counted over all places
    xr_string outside; // the first act outside the frame
    xr_string fault;   // what the check of the state says

    Counters() { std::ranges::fill(values, uncounted); }
    [[nodiscard]] double& operator[](const Of of) { return values[size_t(of)]; }
    [[nodiscard]] double operator[](const Of of) const { return values[size_t(of)]; }

    [[nodiscard]] double least(const Counter& row) const
    {
        return row.of == Of::OwnerChanges ? row.least * size : row.least;
    }
    // Where a level has two lairs, people clear them faster than beasts come back: the curve of beasts is judged over
    // ground like that of the game alone.
    [[nodiscard]] bool counts(const Counter& row) const
    {
        const bool of_packs = row.of == Of::PacksOff || row.of == Of::PacksDrift || row.of == Of::PacksByAge;
        return !std::isnan((*this)[row.of]) && (!of_packs || size > 0.5);
    }
    [[nodiscard]] bool within(const Counter& row) const
    {
        const double value = (*this)[row.of];
        return !counts(row) || (value >= least(row) && value <= row.most);
    }
};

double percent(const double some, const double all) { return all > 0 ? 100 * some / all : 0; }
double apart(const double a, const double b) { return b > 0 ? 100 * std::abs(a / b - 1) : a > 0 ? 100 : 0; }

// ---- counting -------------------------------------------------------------------------------------------------------

struct Remembered // of a place
{
    u8 holder = none8, last = none8; // whose it was at the last, and who lost it to him
    Time lost = 0;
    Time cleared = 0;
};
struct Acquaintance // what the player knows of somebody he met
{
    Time met = 0;
    u32 company = 0;
    Index home = none;
    u8 community = none8, step = 0, health = 0;
    u16 outings = 0;

    [[nodiscard]] bool same(const Acquaintance& other) const
    {
        return company == other.company && home == other.home && community == other.community &&
            step == other.step && health == other.health && outings == other.outings;
    }
};

class Counting
{
public:
    explicit Counting(const Game& game) : m_judge(game.ground(), *game.state), m_began(game.world.now())
    {
        const State& s = *game.state;
        m_places.resize(s.places.size());
        for (const life::Population& population : s.populations)
            m_there.push_back(population.alive >= game.rules().limit.least_faction);
        for (const life::Place& place : game.map().places)
            m_holdable += (place.kinds & held_by_people) != 0;
        m_story_of.assign(game.rules().texts.size(), nullptr);
        for (const life::Story& story : game.rules().stories)
            for (size_t i = 0; i < story.remarks; ++i)
            {
                const auto belong = [&](const life::Words& words) {
                    std::fill_n(m_story_of.begin() + words.first, words.count, &story);
                };
                const life::Remark& remark = game.rules().remarks[story.first_remark + i];
                belong(remark.words);
                for (size_t voice = 0; voice < remark.voices; ++voice)
                    belong(game.rules().voices[remark.first_voice + voice].words);
            }
        m_acts.assign(2, std::vector<u32>(game.rules().activities.size()));
        sample(game);
    }

    void operator()(const Game& game)
    {
        const State& s = *game.state;
        judge(game, m_judge, m_outside);
        entries(game);
        owners(game);
        for (const Intent& said : game.said)
            std::visit([&](const auto& what) { on(game, said, what); }, said.what);
        services(game);
        offers(game);
        entrances(game);
        acquaintances(game);
        for (const life::Account& account : s.accounts)
            m_below_zero += account.due < 0 || account.alive > overflown;
        for (const life::Population& population : s.populations)
            m_below_zero += population.due < 0 || population.alive > overflown;
        if (life::day_of(s.now) != life::day_of(game.before->now))
            sample(game);
        const u32 hour_now = life::hour_of(s.now);
        if (hour_now != life::hour_of(game.before->now) && (hour_now == 14 || hour_now == 2))
            occupations(game, hour_now == 2);
    }

    [[nodiscard]] Counters counted(const Game& game) const
    {
        const State& s = *game.state;
        const double days = double(life::since(s.now, m_began)) / day;
        const double hours = double(life::since(s.now, m_began)) / hour_of_play;
        Counters all;
        all.windows = m_windows;
        all.changes = m_changes;
        all.back = m_back;
        all.size = std::min(double(m_holdable) / terrains_of_the_game, 1.0);
        all.outside = m_outside.first;
        for (const xr_string& fault : game.world.check())
            if (all.fault.empty())
                all.fault = fault;

        all.happened = m_happened;
        for (double& count : all.happened.entries)
            count /= days;
        for (double* const count : {&all.happened.by_people, &all.happened.by_beasts, &all.happened.by_hazards,
                 &all.happened.by_fields, &all.happened.otherwise, &all.happened.packs})
            *count /= days;
        for (auto& [place, times] : all.happened.crowded)
            times = percent(times, m_looks);

        all[Of::Rooted] = m_met ? percent(m_rooted, m_met) : 100;
        all[Of::SameAgain] = otherwise(game);
        if (!m_held.empty())
        {
            std::vector<Time> held = m_held;
            std::ranges::sort(held);
            all[Of::HeldAfter] = double(held[held.size() / 2]) / day;
            all[Of::HeldSoonest] = double(m_soonest) / hour;
        }
        all[Of::OnFoot] = m_to_cleared ? percent(m_on_foot, m_to_cleared) : 100;
        all[Of::Acts] = m_fights / hours;
        all[Of::MetAgain] = m_met_again / days;
        if (m_met_again)
            all[Of::MetChanged] = percent(m_met_changed, m_met_again);
        all[Of::Unserved] = double(m_unserved) / day;
        all[Of::TakenByOthers] = double(m_taken_by_others.size());
        all[Of::OffersSaid] = m_offers_gone ? percent(m_offers_said, m_offers_gone) : 100;
        all[Of::FactionsGone] = m_gone;
        all[Of::LargestShare] = m_largest_share;
        all[Of::OwnerChanges] = days > 0 ? m_changes * 10 / days : 0;
        all[Of::BackSoon] = percent(m_back, m_changes);
        all[Of::AtEntrance] = percent(m_crowded, m_entrances);
        all[Of::BirthsOutside] = m_births_outside;
        all[Of::BelowZero] = m_below_zero;
        all[Of::OutsideFrame] = m_outside.all();
        all[Of::NeutralBroken] = m_neutral_broken;
        all[Of::NoReason] = m_no_reason;
        all[Of::AirTrue] = m_lines ? percent(m_true, m_lines) : 100;
        all[Of::AirRepeated] = m_repeated;
        all[Of::AirHasty] = m_hasty;
        all[Of::AirMatters] = m_most_matters;
        all[Of::AirStories] = m_most_stories;
        acts(all);
        curves(game, all);
        all.sides = sides(game);
        all.breeds = breeds(game);
        return all;
    }

private:
    static constexpr u16 held_by_people = Kinds::Base | Kinds::Camp | Kinds::Outpost;
    static constexpr u32 overflown = 60000; // a count below zero comes round to it
    static constexpr double terrains_of_the_game = 400;
    static constexpr double hour_of_play = 200. * minute; // at the pace the calendar of the game goes

    // ---- what the journal says --------------------------------------------------------------------------------------

    void entries(const Game& game)
    {
        const State& s = *game.state;
        const auto first = std::ranges::lower_bound(s.journal, game.before->next_entry, {}, &life::Entry::number);
        for (const life::Entry& entry : std::span(first, s.journal.end()))
        {
            m_happened.entries[size_t(entry.kind)] += 1;
            if (entry.kind == EntryKind::Killed || entry.kind == EntryKind::Lost)
                (entry.cause == Cause::Person          ? m_happened.by_people :
                        entry.cause == Cause::Beast  ? m_happened.by_beasts :
                        entry.cause == Cause::Hazard ? m_happened.by_hazards :
                        entry.cause == Cause::Field  ? m_happened.by_fields :
                                                       m_happened.otherwise) += 1;
            const bool settled = entry.kind == EntryKind::PlaceSettled || entry.kind == EntryKind::PlaceTaken ||
                entry.kind == EntryKind::NestSettled;
            if (between_others(entry.kind))
                m_fights += level_of(game, entry) == game.camera_level();
            if (entry.place >= m_places.size())
                continue;
            m_neutral_broken += breaks_peace(game, entry);
            Remembered& place = m_places[entry.place];
            if (entry.kind == EntryKind::NestCleared)
                place.cleared = entry.time;
            else if (settled && place.cleared)
            {
                const Time stood = life::since(entry.time, place.cleared);
                m_held.push_back(stood);
                if (entry.kind == EntryKind::NestSettled)
                    m_soonest = std::min(m_soonest, stood);
                place.cleared = 0;
            }
        }
    }

    // What the player could come upon: a fight, a hunt, a robbery, a deal, people at one fire.
    [[nodiscard]] static bool between_others(const EntryKind kind)
    {
        switch (kind)
        {
        case EntryKind::Fought:
        case EntryKind::Fled:
        case EntryKind::Robbed:
        case EntryKind::PaidToll:
        case EntryKind::Hunted:
        case EntryKind::Found:
        case EntryKind::Evening:
        case EntryKind::Helped:
        case EntryKind::Dealt: return true;
        default: return false;
        }
    }

    // (Whoever knows no word is suffered nowhere.)
    [[nodiscard]] static bool breaks_peace(const Game& game, const life::Entry& entry)
    {
        const bool harmed = (entry.kind == EntryKind::Killed && entry.cause == Cause::Person) ||
            entry.kind == EntryKind::Robbed || entry.kind == EntryKind::PaidToll;
        if (!harmed || !(game.map().places[entry.place].kinds & Kinds::Neutral))
            return false;
        const auto community = [&game](const Serial serial) {
            const Index now = game.state->person(serial), before = game.before->person(serial);
            return now != none ? game.state->people[now].community :
                before != none ? game.before->people[before].community : none8;
        };
        const u8 one = community(entry.who), other = community(entry.whom);
        return one == none8 || other == none8 || game.rules().pair(one, other).kind != PairKind::Blood;
    }

    [[nodiscard]] static Index level_of(const Game& game, const life::Entry& entry)
    {
        const life::Map& m = game.map();
        if (entry.vertex < m.vertices.size())
            return m.vertices[entry.vertex].level;
        return entry.place < m.places.size() ? m.places[entry.place].level : none;
    }

    // ---- places -----------------------------------------------------------------------------------------------------

    void owners(const Game& game)
    {
        const State& s = *game.state;
        const State& was = *game.before;
        for (Index i = 0; i < s.places.size(); ++i)
        {
            const u8 before = was.places[i].owner, present = s.places[i].owner;
            if (before == present)
                continue;
            Remembered& place = m_places[i];
            const bool to_beasts = present == none8 && std::ranges::any_of(s.companies, [i](const Company& c) {
                return c.way != Way::Gone && c.family != none8 && c.place == i;
            });
            m_changes += !to_beasts;
            // (Whoever sends others to where his people fell has lost it to nobody.)
            if (before != none8)
                place.holder = before;
            if (present == none8 || present == place.holder)
                continue;
            m_back += present == place.last && life::since(s.now, place.lost) <= 2 * day;
            place.last = place.holder, place.lost = s.now;
            place.holder = present;
        }
    }

    // Who of the wild stands within sight of the middle of a base people hold. The pack a script leads there is its own
    // matter.
    void entrances(const Game& game)
    {
        const State& s = *game.state;
        const life::Map& m = game.map();
        for (Index i = 0; i < std::min(s.companies.size(), game.before->companies.size()); ++i)
            m_happened.packs += s.companies[i].way == Way::Gone && game.before->companies[i].way != Way::Gone &&
                game.before->companies[i].family != none8;
        ++m_looks;
        std::vector<std::pair<Index, u32>> packs_by_level;
        std::vector<Fvector> positions;
        for (Index i = 0; i < s.companies.size(); ++i)
        {
            const Company& c = s.companies[i];
            if (c.way == Way::Gone || c.family == none8 || c.vertex >= m.vertices.size() || c.flags & CompanyFlags::Held)
                continue;
            packs_by_level.emplace_back(m.vertices[c.vertex].level, c.count);
            positions.push_back(life::read::position(m, life::read::where(s, m, game.rules(), i, s.now)));
        }
        for (Index at = 0; at < m.places.size(); ++at)
        {
            const life::Place& place = m.places[at];
            if (!(place.kinds & Kinds::Base) || s.places[at].owner >= game.rules().communities.size())
                continue;
            const Fvector middle = Fvector().set(place.x, place.y, place.z);
            u32 heads = 0;
            for (size_t i = 0; i < positions.size(); ++i)
                if (packs_by_level[i].first == place.level && positions[i].distance_to(middle) < in_sight)
                    heads += packs_by_level[i].second;
            ++m_entrances;
            if (heads <= 6)
                continue;
            ++m_crowded;
            m_happened.crowded[at] += 1;
        }
    }

    void services(const Game& game)
    {
        const State& s = *game.state;
        for (const life::Vacancy& vacancy : s.vacancies)
            if (vacancy.calling < game.rules().callings.size() && game.rules().callings[vacancy.calling].service &&
                vacancy.section && vacancy.place < s.places.size() &&
                game.map().places[vacancy.place].kinds & Kinds::Base)
                m_unserved = std::max(m_unserved, life::since(s.now, vacancy.since));
    }

    void offers(const Game& game)
    {
        const State& s = *game.state;
        const auto going = [&s](const u32 key) {
            const auto offer = std::ranges::find(s.offers, key, &life::Offer::key);
            return offer != s.offers.end() && !offer->over;
        };
        // (What he has taken he ends himself.)
        for (const life::Offer& offer : game.before->offers)
        {
            if (offer.over || offer.taken || going(offer.key))
                continue;
            ++m_offers_gone;
            m_offers_said += std::ranges::any_of(game.said, [&offer](const Intent& said) {
                const auto* const over = std::get_if<intent::OfferOver>(&said.what);
                return over && over->key == offer.key;
            });
        }
        // (What somebody asked for himself over the air ends with him.)
        for (const life::Offer& offer : game.before->offers)
            if (offer.taken && !offer.over && std::ranges::contains(game.taken, offer.key) && !going(offer.key) &&
                !std::ranges::any_of(game.before->talks, [&offer](const life::Talk& talk) {
                    return talk.need == offer.key && talk.flags & life::TalkFlags::Own;
                }))
                m_taken_by_others.insert(offer.key);
    }

    // ---- what it wanted ---------------------------------------------------------------------------------------------

    void on(const Game&, const Intent&, const auto&) {}

    void on(const Game& game, const Intent&, const intent::Bear& bear)
    {
        const State& s = *game.state;
        const State& was = *game.before;
        if (bear.place >= m_places.size())
            return;
        const auto lives_there = [&bear](const Company& c) { return c.way != Way::Gone && c.home == bear.place; };
        if (m_places[bear.place].cleared && std::ranges::none_of(was.companies, lives_there) &&
            std::ranges::none_of(s.companies, lives_there))
        {
            ++m_to_cleared;
            // (Who speaks to nobody has no way in: he turns up.)
            m_on_foot += bear.from != bear.place ||
                (bear.community < game.rules().communities.size() && !game.rules().communities[bear.community].speaks);
        }
        if (bear.family != none8)
        {
            const size_t region = game.map().places[bear.place].region;
            const size_t row = region * game.rules().families.size() + bear.family;
            m_births_outside += row >= s.accounts.size() || s.accounts[row].born < was.now;
        }
        else
        {
            const auto birth = std::ranges::find_if(s.births, [&bear](const life::Birth& one) {
                return one.place == bear.place && one.community == bear.community && one.since == bear.since;
            });
            const bool for_a_role = birth == s.births.end() || birth->vacancy != 0xffff;
            m_births_outside += bear.community >= s.populations.size() ||
                (!for_a_role && s.populations[bear.community].last_party < was.now);
        }
    }

    void on(const Game& game, const Intent& said, const intent::Go& go)
    {
        const State& s = *game.state;
        const Index i = s.company_keyed(said.key);
        if (i == none || s.companies[i].family != none8 || s.companies[i].generation != said.generation)
            return;
        const Company& c = s.companies[i];
        m_no_reason += go.outing >= game.rules().outings.size() && c.urgency == Urgency::Wish &&
            !(c.flags & CompanyFlags::Home);
    }

    // A line of the air: whoever writes is alive, and what he tells of stands in the journal and was not told before.
    void on(const Game& game, const Intent&, const intent::Say& what)
    {
        const State& s = *game.state;
        const auto line = std::ranges::lower_bound(s.said, what.said, {}, &life::Said::number);
        ++m_lines;
        if (line == s.said.end() || line->number != what.said || !m_story_of[line->text])
            return;
        // (Who came and died between two looks is told of by the journal alone.)
        const bool lived = s.person(line->who) != none || game.before->person(line->who) != none ||
            std::ranges::any_of(s.journal, [&line](const life::Entry& entry) {
                return (entry.kind == EntryKind::Killed || entry.kind == EntryKind::Lost) && entry.time >= line->time &&
                    (entry.who == line->who || entry.whom == line->who);
            });
        if (!lived)
            return;
        const life::Story& story = *m_story_of[line->text];
        const bool first = m_talks.insert(line->talk).second;
        m_happened.told[story.name] += first;
        m_happened.mourned += game.rules().texts[line->text].contains("/dead");
        m_happened.wondered += game.rules().texts[line->text].contains("/silence");
        if (first && story.on)
        {
            // Whom the writer does not know he does not name.
            const auto named = [](const Serial told, const Serial real) { return told == nobody || told == real; };
            m_true += std::ranges::any_of(s.journal, [&](const life::Entry& entry) {
                const bool suffered = life::people::passive(entry.kind);
                return u8(entry.kind) == story.on && entry.time <= line->time &&
                    named(line->cast[2], suffered ? entry.whom : entry.who) &&
                    named(line->cast[3], suffered ? entry.who : entry.whom);
            });
            // The talk itself knows what brought it, while it goes on.
            const auto talk = std::ranges::find(s.talks, line->talk, &life::Talk::key);
            if (talk != s.talks.end() && talk->entry)
            {
                m_repeated += !m_told.insert(talk->entry).second;
                // Whoever tells of something has first come to himself.
                const life::Entry* const entry = s.entry(talk->entry);
                m_hasty += !story.urgent && entry && line->time - entry->time < game.rules().limit.air_least;
            }
        }
        else
            ++m_true;
        if (!first || story.urgent)
            return;
        const bool uncaused = !story.on && !story.offer && !story.event && story.call == life::CallKind::None;
        std::deque<Time>& begun = uncaused ? m_stories : m_matters;
        begun.push_back(s.now);
        while (life::since(s.now, begun.front()) >= day)
            begun.pop_front();
        u32& most = uncaused ? m_most_stories : m_most_matters;
        most = std::max(most, u32(begun.size()));
    }

    // ---- people -----------------------------------------------------------------------------------------------------

    // Whom the player finds where he has just arrived. Those whom content binds to a place prove nothing.
    void acquaintances(const Game& game)
    {
        const State& s = *game.state;
        const Index here = game.camera_place();
        if (here == std::exchange(m_camera, here) || here == none)
            return;
        for (Index i = 0; i < s.people.size(); ++i)
        {
            const Person& person = s.people[i];
            if (!person.alive() || person.company >= s.companies.size() || s.companies[person.company].place != here)
                continue;
            // (Who stands where a script has put him is told of by its story.)
            const Company& c = s.companies[person.company];
            if (c.flags & CompanyFlags::Held)
                continue;
            const life::Past& past = s.pasts[i];
            ++m_met;
            // (Whoever has just come has been nowhere yet, and whoever has a home may never have left it.)
            m_rooted += (past.came_by != none || past.origin != none8) && (person.home != none || c.goal != none) &&
                (past.places || person.home == here || c.flags & CompanyFlags::Stranger);
            if (person.freedom >= life::Freedom::Tethered)
                continue;
            const Acquaintance now{.met = s.now, .company = c.key, .home = person.home, .community = person.community,
                .step = person.step, .health = person.health, .outings = past.outings};
            Acquaintance& known = m_known[person.serial];
            if (known.met && life::since(s.now, known.met) >= 12 * hour)
            {
                ++m_met_again;
                m_met_changed += !now.same(known);
            }
            known = now;
        }
    }

    void occupations(const Game& game, const bool night)
    {
        const State& s = *game.state;
        const life::Map& m = game.map();
        std::unordered_map<Index, std::set<u8>> seen;
        for (const Person& person : s.people)
        {
            if (!person.alive() || person.company >= s.companies.size() || person.activity >= m_acts[0].size())
                continue;
            const Index place = s.companies[person.company].place;
            if (place >= m.places.size() || !(m.places[place].kinds & Kinds::Base))
                continue;
            seen[place].insert(person.activity);
            ++m_acts[night][person.activity];
        }
        if (night)
            return;
        size_t most = 0;
        for (const auto& [place, activities] : seen)
            most = std::max(most, activities.size());
        m_occupations += double(most);
        ++m_noons;
        m_asleep.resize(m_acts[0].size());
        for (size_t i = 0; i < m_asleep.size(); ++i)
        {
            const life::Activity& row = game.rules().activities[i];
            m_asleep[i] = row.meets[size_t(life::Need::Rest)] > 0 && row.seats >> u32(SeatKind::Bed) & 1;
        }
    }

    void acts(Counters& all) const
    {
        const double by_day = std::accumulate(m_acts[0].begin(), m_acts[0].end(), 0.0);
        const double by_night = std::accumulate(m_acts[1].begin(), m_acts[1].end(), 0.0);
        if (!m_noons || by_day <= 0 || by_night <= 0)
            return;
        double differs = 0, awake = 0, most = 0;
        for (size_t i = 0; i < m_acts[0].size(); ++i)
        {
            differs += std::abs(m_acts[0][i] / by_day - m_acts[1][i] / by_night) / 2;
            if (m_asleep[i])
                continue;
            awake += m_acts[0][i];
            most = std::max(most, double(m_acts[0][i]));
        }
        all[Of::Occupations] = m_occupations / m_noons;
        all[Of::DayAgainstNight] = 100 * differs;
        all[Of::MostCommon] = percent(most, awake);
    }

    // ---- once a day -------------------------------------------------------------------------------------------------

    [[nodiscard]] static std::vector<Breed> breeds(const Game& game)
    {
        const State& s = *game.state;
        const Rules& r = game.rules();
        constexpr u16 of_no_account =
            CompanyFlags::Held | CompanyFlags::Asked | CompanyFlags::Protected | CompanyFlags::Player;
        std::vector<Breed> all(r.families.size());
        for (const Company& c : s.companies)
            if (c.way != Way::Gone && c.family < all.size() && !(c.flags & of_no_account))
                ++all[c.family].there;
        for (Index region = 0; region < s.regions.size(); ++region)
            for (size_t family = 0; family < all.size(); ++family)
            {
                all[family].fed += ask(s, r, game.map(), [&](const life::Life& life) {
                    return double(life::beasts::fed(life, region, u8(family))) / whole;
                });
                all[family].admitted += s.accounts[region * all.size() + family].quota;
            }
        return all;
    }

    [[nodiscard]] static std::vector<Side> sides(const Game& game)
    {
        const State& s = *game.state;
        const Rules& r = game.rules();
        const s32 age = life::read::age(s, r, none);
        std::vector<Side> all(s.populations.size());
        for (const Person& person : s.people)
            if (person.alive() && person.community < all.size())
                ++all[person.community].free[size_t(person.freedom)];
        for (const life::PlaceState& place : s.places)
            if (place.owner < all.size())
                ++all[place.owner].places;
        for (size_t i = 0; i < all.size(); ++i)
        {
            const life::Population& population = s.populations[i];
            all[i].start = population.start;
            all[i].there = population.alive;
            s64 wanted = s64(population.start) * r.communities[i].population(age) / whole * s.people_option / whole;
            if (s.people_option > 0)
                wanted = std::max<s64>(wanted, std::min<u32>(population.start, r.limit.least_faction));
            // (Whom the content needs is lost to no cause of the life.)
            all[i].wanted = std::max(double(wanted), all[i].free[2] + all[i].free[3]);
        }
        return all;
    }

    void sample(const Game& game)
    {
        const State& s = *game.state;
        const Rules& r = game.rules();
        const size_t at = life::since(s.now, m_began) / window;
        m_windows.resize(std::max(m_windows.size(), at + 1));
        Window& ten = m_windows[at];
        ++ten.days;

        u32 gone = 0, there = 0;
        const std::vector<Side> all = sides(game);
        for (size_t i = 0; i < all.size(); ++i)
        {
            ten.wanted += all[i].wanted;
            there += s.populations[i].alive;
            gone += m_there[i] && !s.populations[i].alive;
        }
        ten.people += there;
        m_gone = std::max(m_gone, gone);

        const u32 packs_now = packs(s);
        ten.packs += packs_now;
        ten.fed += ask(s, r, game.map(), [&](const life::Life& life) {
            double fed = 0;
            for (Index region = 0; region < s.regions.size(); ++region)
                for (size_t family = 0; family < r.families.size(); ++family)
                    fed += double(life::beasts::fed(life, region, u8(family))) / whole;
            return fed;
        });
        const auto companies = std::ranges::count_if(s.companies, [](const Company& c) { return c.way != Way::Gone; });
        ten.objects += double(there) + double(companies) + double(s.births.size() + s.offers.size() + s.fights.size() +
            s.truces.size() + s.pursuits.size() + s.absent.size());

        std::vector<u32> held(s.populations.size());
        for (const life::PlaceState& place : s.places)
            if (place.owner < held.size())
                ++held[place.owner];
        if (!held.empty())
            m_largest_share = std::max(m_largest_share, percent(*std::ranges::max_element(held), m_holdable));
    }

    void curves(const Game& game, Counters& all) const
    {
        double people = 0, beasts = 0;
        // (In the first ten days who was there at the start finds his place.)
        for (size_t i = 1; i < m_windows.size(); ++i)
        {
            const Window& ten = m_windows[i];
            if (ten.days < 5)
                continue;
            people = std::max(people, apart(ten.people, ten.wanted));
            beasts = std::max(beasts, apart(ten.packs, ten.fed));
        }
        all[Of::PeopleOff] = people;
        all[Of::PacksOff] = beasts;

        const auto mean = [this](const size_t i, const double Window::* what) {
            return m_windows[i].*what / m_windows[i].days;
        };
        constexpr size_t first = 1, last = 11; // of 120 days: the days 10 to 20 and 110 to 120
        if (m_windows.size() <= last)
            return;
        if (!game.course().speed)
        {
            all[Of::PeopleDrift] = apart(mean(last, &Window::people), mean(first, &Window::people));
            all[Of::PacksDrift] = apart(mean(last, &Window::packs), mean(first, &Window::packs));
        }
        const auto over = [&](const size_t i) {
            return mean(i, &Window::objects) / std::max(mean(i, &Window::wanted) + mean(i, &Window::fed), 1.0);
        };
        all[Of::Grown] = 100 * (over(last) / over(3) - 1);
    }

    // Twenty times the same second out of a save, and an hour more.
    [[nodiscard]] static u32 otherwise(const Game& game)
    {
        life::Alone alone;
        u64 first = 0;
        u32 differ = 0;
        for (u32 i = 0; i < 20; ++i)
        {
            World world(game.ground().rules, game.ground().map);
            xr_string refused;
            if (!load(world, *game.state, alone, &refused))
                return 20;
            world.step({}, world.now() + hour, alone);
            const u64 sum = likeness(*world.publish());
            differ += i && sum != first;
            if (!i)
                first = sum;
        }
        return differ;
    }

    Judge m_judge;
    Outside m_outside;
    Happened m_happened; // counts, till they are asked for
    Time m_began;
    std::vector<Remembered> m_places;
    std::vector<bool> m_there; // communities: more than a handful of them at the start
    std::vector<std::vector<u32>> m_acts; // by day and by night: how often each was seen in a base
    std::vector<bool> m_asleep;
    std::vector<Window> m_windows;
    std::vector<Time> m_held; // how long cleared places stood empty
    std::unordered_map<Serial, Acquaintance> m_known;
    std::set<u32> m_told, m_taken_by_others;
    std::set<u32> m_talks;
    std::deque<Time> m_matters, m_stories;    // of the air, begun within a day
    std::vector<const life::Story*> m_story_of; // by Rules::texts
    Index m_camera = none;
    Time m_unserved = 0;
    double m_largest_share = 0, m_occupations = 0;
    u32 m_holdable = 0, m_noons = 0, m_changes = 0, m_back = 0, m_gone = 0;
    u32 m_fights = 0, m_met = 0, m_rooted = 0, m_met_again = 0, m_met_changed = 0;
    u32 m_to_cleared = 0, m_on_foot = 0, m_births_outside = 0, m_below_zero = 0;
    u32 m_offers_gone = 0, m_offers_said = 0;
    Time m_soonest = life::never;
    u32 m_entrances = 0, m_crowded = 0, m_looks = 0, m_neutral_broken = 0;
    u32 m_no_reason = 0, m_lines = 0, m_true = 0, m_repeated = 0, m_hasty = 0,
        m_most_matters = 0, m_most_stories = 0;
};

// ---- runs -----------------------------------------------------------------------------------------------------------

struct Combination
{
    s32 speed, people;
};
constexpr Combination combinations[]{{0, 500}, {0, 1000}, {0, 1250}, {1000, 500}, {1000, 1000}, {1000, 1250},
    {2000, 500}, {2000, 1000}, {2000, 1250}, {500, 1000}};
constexpr size_t at_one = 4, at_half = 9; // two that are held against each other
constexpr size_t of_the_plan = 9;         // the last is there for the other

std::string name_of(const Combination& of)
{
    string128 text;
    xr_sprintf(text, "speed %g, people %g", of.speed / 1000.0, of.people / 1000.0);
    return text;
}

Counters count(const Ground& ground, const Combination& of, const u64 seed, const u32 days)
{
    life::Alone alone;
    Game game(ground, {.seed = seed, .speed = of.speed, .people = of.people, .slice = hour}, alone);
    Counting counting(game);
    game.live(days * day, [&counting](const Game& after) { counting(after); });
    return counting.counted(game);
}

// The ten days before one age at two speeds: the days 50 to 60 of the one are the days 100 to 120 of the other.
void compare(Counters& one, const Counters& half)
{
    const auto of_age = [&](const double Window::* what) {
        const Window &a = one.windows[5], &b = half.windows[10], &c = half.windows[11];
        return apart(a.*what / a.days, (b.*what + c.*what) / (b.days + c.days));
    };
    if (one.windows.size() < 6 || half.windows.size() < 12)
        return;
    one[Of::PeopleByAge] = of_age(&Window::people);
    one[Of::PacksByAge] = of_age(&Window::packs);
}

const std::vector<Counters>& runs()
{
    static const std::vector<Counters> all = [] {
        std::vector<Counters> counted(std::size(combinations));
        const Ground& land = ground();
        side_by_side(counted.size(), [&](const size_t i) { counted[i] = count(land, combinations[i], 240, 120); });
        compare(counted[at_one], counted[at_half]);
        return counted;
    }();
    return all;
}

void hold(const std::initializer_list<Of> counters)
{
    const std::vector<Counters>& all = runs();
    for (size_t i = 0; i < of_the_plan; ++i)
        for (const Of of : counters)
        {
            const Counter& row = table[size_t(of)];
            CHECK(all[i].within(row), "%s: %s: %.2f, and %.2f to %.2f are allowed", name_of(combinations[i]).c_str(),
                row.text, all[i][of], all[i].least(row), row.most);
        }
}

// ---- a world out of a file ------------------------------------------------------------------------------------------

// `known`: the rows of that world when they are not the ones that ship.
std::optional<Ground> ground_out_of(const std::string& file, xr_string& why, const Rows* const known = nullptr)
{
    life::record::WholeWorld read;
    if (!life::record::read(std::span(reinterpret_cast<const u8*>(file.data()), file.size()), read))
    {
        why = "it holds no world, or one of another build";
        return {};
    }
    const size_t factions = read.communities.size();
    if (!factions || read.relations.size() != factions * factions)
    {
        why = "its relations are incomplete";
        return {};
    }
    std::string text = patched(shipped_text()) + "\n[communities_relations]\n";
    for (size_t a = 0; a < factions; ++a)
    {
        text += read.communities[a].c_str();
        for (size_t b = 0; b < factions; ++b)
            text += (b ? ", " : " = ") + std::to_string(read.relations[a * factions + b]);
        text += '\n';
    }
    const Rows described = known ? *known : rows_of(text, read.communities);
    const auto map = std::make_shared<life::Map>(std::move(read.map));
    Threads team(all_threads());
    map->finish(team);

    State state;
    life::record::Pending pending;
    xr_vector<u8> asleep;
    if (!life::record::read(read.state, *described.rules, *map, state, pending, asleep, why))
        return {};
    Ground made{.rules = described.rules, .squads = described.squads, .map = map, .lines = state.lines};
    if (map->places.empty() || made.lines.size() != map->places.size() * made.columns())
    {
        why = "it holds no terrains, or nobody has asked their birth lines yet";
        return {};
    }
    std::vector<u8> owners;
    for (const life::PlaceState& place : state.places)
        owners.push_back(place.owner);
    tell_of_the_land(made, owners, state.player.community);

    // The numbers of the game lie anywhere below 65,536; a run gives new ones above the last.
    std::map<u16, u16> numbers;
    const auto renumber = [&numbers](u16& object) {
        if (object != 0xffff)
            object = numbers.try_emplace(object, u16(numbers.size() + 1)).first->second;
    };
    for (Fact& fact : census_of(state))
    {
        fact.time = begins;
        if (auto* const squad = std::get_if<fact::SquadHere>(&fact.what))
            renumber(squad->object);
        else if (auto* const person = std::get_if<fact::PersonHere>(&fact.what))
            renumber(person->object), renumber(person->squad);
        // Nobody stands before a player here: whom the game led when the file was written walks by himself.
        if (auto* const squad = std::get_if<fact::SquadHere>(&fact.what))
            squad->flags = u16(squad->flags & ~CompanyFlags::Online);
        else if (auto* const person = std::get_if<fact::PersonHere>(&fact.what))
            person->online = false;
        made.census.push_back(std::move(fact));
    }
    made.objects = u16(numbers.size());
    return made;
}

int print_table(const int argc, char** argv)
{
    const u32 days = argc > 0 ? u32(std::clamp(atoi(argv[0]), 1, 1000)) : 0;
    const u32 seeds = argc > 1 ? u32(std::clamp(atoi(argv[1]), 1, 1000)) : 0;
    if (!days || !seeds || argc > 3)
    {
        printf("life_table <days> <seeds> [<a file with a world>]\n");
        return 2;
    }
    Core.Initialize("GrizzlyTests", "", false);

    Ground land;
    if (argc == 3)
    {
        const std::string file = whole_file(argv[2]);
        xr_string why;
        std::optional<Ground> read = ground_out_of(file, why);
        if (!read)
        {
            printf("%s cannot be read: %s\n", argv[2], why.c_str());
            return 1;
        }
        land = std::move(*read);
    }
    else
        land = ground_of(invented_rows());

    constexpr size_t kinds = std::size(combinations);
    std::vector<Counters> all(kinds * seeds);
    const tests::Stopwatch took;
    side_by_side(all.size(), [&](const size_t i) {
        all[i] = count(land, combinations[i % kinds], i / kinds + 1, days);
    });
    for (u32 seed = 0; seed < seeds; ++seed)
        compare(all[seed * kinds + at_one], all[seed * kinds + at_half]);

    printf("%zu places, %zu people and squads, %u days, %u seeds, %zu runs, %.0f s\n\n", land.map->places.size(),
        land.census.size(), days, seeds, all.size(), took.ms() / 1000);
    printf("%2s  %-62s %17s %10s %10s %10s %11s\n", "#", "counter", "limits", "mean", "least", "most", "within");
    for (const Counter& row : table)
    {
        double sum = 0, least = no_limit, most = -no_limit;
        u32 known = 0, good = 0;
        for (const Counters& one : all)
        {
            const double value = one[row.of];
            if (std::isnan(value))
                continue;
            ++known;
            good += one.within(row);
            sum += value;
            least = std::min(least, value);
            most = std::max(most, value);
        }
        string128 limits;
        if (std::isinf(row.most))
            xr_sprintf(limits, "%g at least", row.least);
        else if (std::isinf(row.least))
            xr_sprintf(limits, "%g at most", row.most);
        else
            xr_sprintf(limits, "%g to %g", row.least, row.most);
        printf("%2u  %-62s %17s ", row.number, row.text, limits);
        if (known)
            printf("%10.2f %10.2f %10.2f %5u of %u\n", sum / known, least, most, good, known);
        else
            printf("not counted here\n");
    }

    printf("\nPeople and packs, there and wanted, by tens of days:\n");
    for (size_t kind = 0; kind < kinds; ++kind)
    {
        printf("  %-24s", name_of(combinations[kind]).c_str());
        for (size_t ten = 0; ten < all[kind].windows.size(); ++ten)
        {
            Window sum;
            for (size_t i = kind; i < all.size(); i += kinds)
            {
                const Window& one = all[i].windows[ten];
                sum.people += one.people, sum.wanted += one.wanted, sum.packs += one.packs, sum.fed += one.fed;
                sum.days += one.days;
            }
            const double held = std::max(sum.days, 1u);
            printf(" %4.0f/%-4.0f%4.0f/%-4.0f|", sum.people / held, sum.wanted / held, sum.packs / held, sum.fed / held);
        }
        printf("\n");
    }

    const auto mean = [&](const size_t kind, const auto& what) {
        double sum = 0;
        for (size_t i = kind; i < all.size(); i += kinds)
            sum += what(all[i].happened);
        return sum / seeds;
    };
    const auto row_of = [&](const pcstr text, const auto& what) {
        double most = 0;
        for (size_t kind = 0; kind < kinds; ++kind)
            most = std::max(most, mean(kind, what));
        if (most <= 0)
            return;
        printf("  %-28s", text);
        for (size_t kind = 0; kind < kinds; ++kind)
            printf(" %8.2f", mean(kind, what));
        printf("\n");
    };
    printf("\nWhat happens on a day of the whole Zone, by speed and people:\n  %-28s", "");
    for (const Combination& kind : combinations)
        printf(" %4g %3g", kind.speed / 1000.0, kind.people / 1000.0);
    printf("\n");
    for (size_t i = 1; i < std::size(life::names::entries); ++i)
        row_of(life::names::entries[i], [i](const Happened& one) { return one.entries[i]; });
    row_of("died by people", [](const Happened& one) { return one.by_people; });
    row_of("died by beasts", [](const Happened& one) { return one.by_beasts; });
    row_of("died by hazards", [](const Happened& one) { return one.by_hazards; });
    row_of("died by fields", [](const Happened& one) { return one.by_fields; });
    row_of("died otherwise", [](const Happened& one) { return one.otherwise; });
    row_of("packs gone", [](const Happened& one) { return one.packs; });
    printf("\nFactions on the last day at speed 1, people 1: start, there, wanted; free, of a household, tethered, fixed; "
           "places\n");
    for (size_t i = 0; i < land.rules->communities.size(); ++i)
    {
        const auto of = [&](const auto& what) {
            double sum = 0;
            for (size_t run = at_one; run < all.size(); run += kinds)
                sum += what(all[run].sides[i]);
            return sum / seeds;
        };
        if (of([](const Side& side) { return side.start + side.there; }) <= 0)
            continue;
        printf("  %-12s %5.0f %5.0f %5.0f ", land.rules->communities[i].name.c_str(),
            of([](const Side& side) { return side.start; }), of([](const Side& side) { return side.there; }),
            of([](const Side& side) { return side.wanted; }));
        for (size_t freedom = 0; freedom < 4; ++freedom)
            printf(" %5.0f", of([freedom](const Side& side) { return side.free[freedom]; }));
        printf("  %5.0f\n", of([](const Side& side) { return side.places; }));
    }
    printf("\nFamilies on the last day at speed 1, people 1, in packs: there, fed, admitted\n");
    for (size_t i = 0; i < land.rules->families.size(); ++i)
    {
        Breed sum;
        for (size_t run = at_one; run < all.size(); run += kinds)
        {
            const Breed& one = all[run].breeds[i];
            sum.there += one.there / seeds, sum.fed += one.fed / seeds, sum.admitted += one.admitted / seeds;
        }
        if (sum.there + sum.fed > 0)
            printf("  %-12s %5.0f %5.0f %5.0f\n", land.rules->families[i].name.c_str(), sum.there, sum.fed, sum.admitted);
    }
    printf("\nBases with a crowd of beasts at the entrance, %% of the time:\n");
    for (Index at = 0; at < land.map->places.size(); ++at)
        row_of(land.map->places[at].name.c_str(), [at](const Happened& one) {
            const auto found = one.crowded.find(at);
            return found != one.crowded.end() ? found->second : 0;
        });

    u32 mourned = 0, wondered = 0;
    for (const Counters& one : all)
        mourned += one.happened.mourned, wondered += one.happened.wondered;
    printf("\nStories, the times each has begun in all the runs; %u words for a death in one, %u for a silence:\n",
        mourned, wondered);
    for (const life::Story& story : land.rules->stories)
    {
        u32 times = 0;
        for (const Counters& one : all)
            if (const auto found = one.happened.told.find(story.name); found != one.happened.told.end())
                times += found->second;
        printf("  %-52s %6u\n", story.name.c_str(), times);
    }

    printf("\nOutside the limits:\n");
    for (size_t i = 0; i < all.size(); ++i)
    {
        const std::string of = name_of(combinations[i % kinds]);
        for (const Counter& row : table)
            if (!all[i].within(row))
                printf("  %s, seed %zu: %2u %s: %.2f\n", of.c_str(), i / kinds + 1, row.number, row.text,
                    all[i][row.of]);
        if (!all[i].outside.empty())
            printf("  %s, seed %zu: %s\n", of.c_str(), i / kinds + 1, all[i].outside.c_str());
        if (!all[i].fault.empty())
            printf("  %s, seed %zu: %s\n", of.c_str(), i / kinds + 1, all[i].fault.c_str());
    }
    return 0;
}
const tests::Role table_role{"life_table", &print_table};
} // namespace

TEST(life_world, stays_in_order)
{
    const std::vector<Counters>& all = runs();
    for (size_t i = 0; i < all.size(); ++i)
        CHECK(all[i].fault.empty(), "%s: %s", name_of(combinations[i]).c_str(), all[i].fault.c_str());
}

TEST(life_world, factions_live_and_places_change_hands)
{
    hold({Of::FactionsGone, Of::LargestShare, Of::OwnerChanges});
}

// (One run has too few changes for a share of a hundred.)
TEST(life_world, a_place_is_not_handed_to_and_fro)
{
    u32 back = 0, changes = 0;
    for (const Counters& one : runs())
        back += one.back, changes += one.changes;
    const Counter& row = table[size_t(Of::BackSoon)];
    CHECK(percent(back, changes) <= row.most, "%u of %u changes gave a place back within two days", back, changes);
}

TEST(life_world, no_crowd_at_an_entrance) { hold({Of::AtEntrance}); }

TEST(life_world, neutral_ground_is_left_in_peace) { hold({Of::NeutralBroken}); }

TEST(life_world, births_keep_to_their_accounts) { hold({Of::BirthsOutside, Of::BelowZero}); }

TEST(life_world, numbers_follow_the_curve)
{
    hold({Of::PeopleOff, Of::PacksOff, Of::PeopleDrift, Of::PacksDrift});
}

TEST(life_world, half_the_speed_is_the_same_age_later) { hold({Of::PeopleByAge, Of::PacksByAge}); }

TEST(life_world, nothing_piles_up) { hold({Of::Grown}); }

TEST(life_world, nobody_leaves_his_frame)
{
    hold({Of::OutsideFrame});
    const std::vector<Counters>& all = runs();
    for (size_t i = 0; i < all.size(); ++i)
        CHECK(all[i].outside.empty(), "%s: %s", name_of(combinations[i]).c_str(), all[i].outside.c_str());
}

// What these runs can tell of the rest of the table; what is a matter of taste there is not judged by an invented land.
TEST(life_world, what_is_never_wrong)
{
    hold({Of::SameAgain, Of::TakenByOthers, Of::OffersSaid, Of::NoReason, Of::AirTrue, Of::AirRepeated, Of::AirHasty, Of::AirMatters,
        Of::AirStories});
}

// The file of a whole world, as the role above reads it.
TEST(life_world, a_world_in_a_file)
{
    life::Alone alone;
    Game game(ground(), {.seed = 7}, alone);
    game.live(2 * day);
    xr_vector<u8> bytes;
    life::record::write(*game.state, game.rules(), game.map(), bytes);
    const std::string file(reinterpret_cast<const char*>(bytes.data()), bytes.size());

    life::record::WholeWorld read;
    CHECK(life::record::read(std::span<const u8>(bytes), read));
    CHECK(read.communities.size() == game.rules().communities.size() &&
        read.relations.size() == game.rules().pairs.size());
    CHECK(read.map.places.size() == game.map().places.size() && read.map.marks == game.map().marks);
    if (!read.map.places.empty())
    {
        const life::Place &one = read.map.places.back(), &other = game.map().places.back();
        CHECK(one.name == other.name && one.object == other.object && std::ranges::equal(one.seats_of, other.seats_of));
    }

    xr_string why;
    if (const std::optional<Ground> land = ground_out_of(file, why, &rows()))
    {
        CHECK(land->map->far == game.map().far);
        Game again(*land, {.seed = 7}, alone);
        CHECK(living(*again.state) == living(*game.state) && packs(*again.state) == packs(*game.state));
        again.live(day);
        in_order(again.world, "a day after the file");
    }
    else
        CHECK(false, "the file is refused: %s", why.c_str());

    for (const size_t cut : {size_t(0), size_t(7), file.size() / 2, file.size() - 1})
        CHECK(!ground_out_of(file.substr(0, cut), why, &rows()), "%zu bytes of it are taken for a world", cut);
}
