// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The frame of the life (docs/dead-air/LIFE.md, 7): what a faction, a kind of squad and a rank never
// do is not offered to them. The table of what each does lies in golden/life/frame.txt and is reviewed by hand.
#include "xrCore/xrCore.h"

#include "life_worlds.h"

#include <iomanip>

namespace
{
using namespace worlds;
using life::Life;

// ---- the table ------------------------------------------------------------------------------------------------------

std::string table_of_the_frame(const Rules& r)
{
    constexpr pcstr reaches[]{"level", "home", "near", "anywhere"};
    constexpr pcstr marks[]{"-", "o", "+"}; // by May
    std::ostringstream out;
    out << std::left;
    const auto name = [&](const pcstr what) { out << std::setw(20) << what; };
    const auto head = [&](const pcstr what, const pcstr last) {
        name(what);
        for (const Outing& outing : r.outings)
            out << std::setw(8) << outing.name.c_str();
        out << last << '\n';
    };
    const auto acts = [&](const May* const row) {
        for (size_t i = 0; i < r.outings.size(); ++i)
            out << std::setw(8) << marks[size_t(row[i])];
    };

    head("faction", "how far, and what beyond");
    for (const Community& row : r.communities)
    {
        name(row.name.c_str());
        acts(row.acts);
        out << reaches[size_t(row.reach)];
        for (size_t i = 0; i < r.outings.size(); ++i)
            if (row.beyond >> i & 1)
                out << ' ' << r.outings[i].name.c_str();
        out << '\n';
    }
    out << '\n';
    head("kind of squad", "least, and what else holds");
    for (const life::SquadKind& row : r.squads)
    {
        name(row.name.c_str());
        acts(row.acts);
        out << u32(row.least) << (row.only_orders ? " by order alone" : "")
            << (row.guards_needed ? " a guard for each" : "") << (row.snipers ? " never in the first line" : "")
            << '\n';
    }
    out << '\n';
    head("step of rank", "hardest region alone and led, and what else holds");
    for (size_t i = 0; i < r.steps.size(); ++i)
    {
        const life::Step& row = r.steps[i];
        name(std::to_string(i + 1).c_str());
        acts(row.acts);
        out << u32(row.alone) << ' ' << u32(row.led) << (row.leads ? "" : " does not lead")
            << (row.night_road ? "" : " not at night") << (row.outer_post ? "" : " not at an outer post") << '\n';
    }
    out << "\nwho takes whose people\n";
    for (const Community& row : r.communities)
        if (row.joins)
        {
            name(row.name.c_str());
            pcstr between = "";
            for (size_t i = 0; i < r.communities.size(); ++i)
                if (row.joins & community_bit(u8(i)))
                    out << std::exchange(between, " ") << r.communities[i].name.c_str();
            out << '\n';
        }
    return out.str();
}

// ---- masks ----------------------------------------------------------------------------------------------------------

// Nothing is forbidden to anybody.
void open_all(Rules& r)
{
    for (Community& row : r.communities)
    {
        row.known = true;
        std::ranges::fill(row.acts, May::Always);
        row.reach = life::Reach::Anywhere;
    }
    for (life::SquadKind& row : r.squads)
    {
        std::ranges::fill(row.acts, May::Always);
        row.least = 1;
        row.guards_needed = row.only_orders = false;
    }
    for (life::Step& row : r.steps)
    {
        std::ranges::fill(row.acts, May::Always);
        row.alone = row.led = 100;
        row.night_road = true;
    }
    for (Outing& row : r.outings)
    {
        row.least = 1;
        row.most = 100;
    }
}

// The world of its first morning, in which everybody would be glad to go home.
State first_morning()
{
    life::Alone alone;
    World world(ground().rules, ground().map);
    world.compose({.seed = 5, .start = s64(begins) * 1000, .now = begins, .fresh = true}, ground().census, alone);
    State s = *world.publish();
    for (life::Past& past : s.pasts)
        past.homeward = 1;
    return s;
}

bool may(const State& s, const Rules& r, const Index company, const u8 outing, const Index place)
{
    return ask(s, r, *ground().map, [&](const Life& life) { return life::frame::may(life, company, outing, place); });
}
bool may(const State& s, const Rules& r, const Index company, const u8 outing)
{
    return ask(s, r, *ground().map, [&](const Life& life) { return life::frame::may(life, company, outing); });
}

struct Act // that nothing forbids when all is open: on another level than that where the company is and lives
{
    Index company = none, place = none;
    u8 outing = none8;
};

std::vector<Act> acts_of(const State& s, const Rules& open)
{
    const life::Map& map = *ground().map;
    std::vector<Act> acts;
    for (u8 outing = 0; outing < open.outings.size(); ++outing)
    {
        const auto find = [&]() -> Act {
            for (Index company = 0; company < s.companies.size(); ++company)
            {
                const Company& c = s.companies[company];
                if (!may(s, open, company, outing) || c.home == none || c.place == none)
                    continue;
                for (Index place = 0; place < map.places.size(); ++place)
                    if (const Index level = map.places[place].level; level != map.places[c.home].level &&
                        level != map.places[c.place].level && may(s, open, company, outing, place))
                        return {company, place, outing};
            }
            return {};
        };
        const Act act = find();
        CHECK(act.company != none, "%s: when all is open nobody can do it", open.outings[outing].name.c_str());
        if (act.company != none)
            acts.push_back(act);
    }
    return acts;
}

struct Mask
{
    const char* name;
    void (*close)(Rules&, const Company&, u8 outing);
    bool alone;   // of this act and no other
    bool at_once; // without asking for the place
    bool leaving; // nobody is kept from the way out by the others
};

constexpr Mask masks[]{
    {"the faction", [](Rules& r, const Company& c, const u8 o) { r.communities[c.community].acts[o] = May::Never; },
        true, true, true},
    {"the kind of squad", [](Rules& r, const Company& c, const u8 o) { r.squads[c.kind].acts[o] = May::Never; },
        true, true, true},
    {"the rank", [](Rules& r, const Company& c, const u8 o) { r.steps[c.step].acts[o] = May::Never; },
        true, true, true},
    {"orders alone", [](Rules& r, const Company& c, u8) { r.squads[c.kind].only_orders = true; },
        false, true, true},
    {"too few for it", [](Rules& r, const Company&, const u8 o) { r.outings[o].least = 100; },
        true, true, false},
    {"too many for it", [](Rules& r, const Company&, const u8 o) { r.outings[o].most = 0; },
        true, true, false},
    {"a squad that is not whole", [](Rules& r, const Company& c, u8) { r.squads[c.kind].least = 100; },
        false, true, false},
    {"the kind of place", [](Rules& r, const Company&, const u8 o) { r.outings[o].goal = Kinds::Underground; },
        true, false, true},
    {"the hardness of the region",
        [](Rules& r, const Company&, u8) {
            for (life::Step& step : r.steps)
                step.alone = step.led = 0;
        },
        false, false, false},
    {"the reach", [](Rules& r, const Company& c, u8) { r.communities[c.community].reach = life::Reach::Level; },
        false, false, false},
};
} // namespace

TEST(life_frame, the_table_is_the_reviewed_one)
{
    tests::golden("life/frame.txt", table_of_the_frame(*described_rows().rules));
}

TEST(life_frame, each_mask_alone)
{
    const State s = first_morning();
    const Rows open = changed(rows(), open_all);
    for (const Act& act : acts_of(s, *open.rules))
    {
        const Company& c = s.companies[act.company];
        const Outing& row = open.rules->outings[act.outing];
        const u32 before = life::admitted(s, *open.rules, *ground().map, act.company);
        for (const Mask& mask : masks)
        {
            const Rows closed = changed(open, [&](Rules& r) { mask.close(r, c, act.outing); });
            const bool holds = mask.leaving || row.kind != OutingKind::Leaving;
            CHECK(may(s, *closed.rules, act.company, act.outing, act.place) == !holds, "%s: %s", row.name.c_str(),
                mask.name);
            CHECK(may(s, *closed.rules, act.company, act.outing) == !(holds && mask.at_once), "%s: %s, without a place",
                row.name.c_str(), mask.name);
            if (mask.alone)
                CHECK((life::admitted(s, *closed.rules, *ground().map, act.company) | 1u << act.outing) == before,
                    "%s: %s closed something else too", row.name.c_str(), mask.name);
        }
    }
}

TEST(life_frame, places_and_hours_close_too)
{
    const State s = first_morning();
    const Rows open = changed(rows(), open_all);
    const Rows by_day = changed(open, [](Rules& r) {
        for (life::Step& step : r.steps)
            step.night_road = false;
    });
    State night = s;
    night.now = begins - 9 * hour + 23 * hour;
    for (const Act& act : acts_of(s, *open.rules))
    {
        const pcstr name = open.rules->outings[act.outing].name.c_str();
        const OutingKind kind = open.rules->outings[act.outing].kind;
        for (const u8 flag : {PlaceFlags::Closed, PlaceFlags::Claimed, PlaceFlags::Told})
        {
            State marked = s;
            marked.places[act.place].flags = u8(marked.places[act.place].flags | flag);
            const bool leaves_it = flag != PlaceFlags::Told || kind == OutingKind::Hunt || kind == OutingKind::Raid;
            CHECK(may(marked, *open.rules, act.company, act.outing, act.place) == !leaves_it, "%s: the mark %u", name,
                u32(flag));
        }
        CHECK(may(s, *by_day.rules, act.company, act.outing, act.place), "%s by day", name);
        CHECK(may(night, *open.rules, act.company, act.outing, act.place), "%s at night", name);
        CHECK(!may(night, *by_day.rules, act.company, act.outing, act.place), "%s at night, who keeps to the day",
            name);
    }
}

// Whoever has a leader above him is let where he may not go alone.
TEST(life_frame, a_higher_leader_takes_him_farther)
{
    const State s = first_morning();
    const Rows open = changed(rows(), open_all);
    const auto mixed = [&](const Company& c) {
        const Index leader = life::companies::leader(s, c);
        for (Index i = c.first; i < s.people.size() && leader != none; i = s.people[i].next)
            if (s.people[i].step < s.people[leader].step)
                return true;
        return false;
    };
    const std::vector<Act> acts = acts_of(s, *open.rules);
    u32 asked = 0;
    for (Index i = 0; i < s.companies.size() && !asked; ++i)
    {
        const Company& c = s.companies[i];
        if (c.way == Way::Gone || c.family != none8 || !mixed(c))
            continue;
        const u8 above = s.people[life::companies::leader(s, c)].step;
        const auto with = [&](const u8 led) {
            return changed(open, [&](Rules& r) {
                for (u32 step = 0; step < Limits::steps; ++step)
                {
                    r.steps[step].alone = step < above ? 0 : 100;
                    r.steps[step].led = led;
                }
            });
        };
        for (const Act& act : acts)
            if (open.rules->outings[act.outing].kind != OutingKind::Leaving && c.home != none &&
                ground().map->places[c.home].level != ground().map->places[act.place].level &&
                may(s, *open.rules, i, act.outing, act.place))
            {
                ++asked;
                CHECK(may(s, *with(100).rules, i, act.outing, act.place), "led he may not go");
                CHECK(!may(s, *with(0).rules, i, act.outing, act.place), "led nowhere he goes all the same");
            }
    }
    CHECK(asked, "nobody is led by one above him");
}

// The frame against the judge, who was written by itself: the same rows, drawn at random.
TEST(life_frame, the_judge_agrees)
{
    const State s = first_morning();
    const Rows open = changed(rows(), open_all);
    const life::Map& map = *ground().map;
    Dice dice{0x6672616d65, 1, 0};
    u32 admitted = 0, refused = 0;
    for (u32 round = 0; round < 40; ++round)
    {
        Ground drawn = ground();
        drawn.rules = changed(open, [&](Rules& r) {
            const auto draw = [&](May (&row)[Limits::outings]) {
                for (May& may_it : row)
                    may_it = dice.chance(850) ? May::Always : May::Never;
            };
            for (Community& row : r.communities)
            {
                draw(row.acts);
                row.known = dice.chance(700);
                row.reach = life::Reach(dice.below(4));
                row.beyond = dice.next() & dice.next();
            }
            for (life::SquadKind& row : r.squads)
            {
                draw(row.acts);
                row.only_orders = dice.chance(100);
            }
            for (life::Step& row : r.steps)
            {
                draw(row.acts);
                row.alone = row.led = u8(dice.below(121));
            }
        }).rules;
        const Judge judge(drawn, s);
        for (u32 i = 0; i < 1500; ++i)
        {
            const Index company = Index(dice.below(u32(s.companies.size())));
            const Index place = Index(dice.below(u32(map.places.size())));
            const u8 outing = u8(dice.below(u32(open.rules->outings.size())));
            if (!may(s, *open.rules, company, outing, place))
                continue;
            const pcstr why = judge.journey(s, s.companies[company], {.goal = place, .outing = outing});
            const bool opens = may(s, *drawn.rules, company, outing, place);
            ++(opens ? admitted : refused);
            CHECK(opens == !why, "%s of company %u to %s: %s", open.rules->outings[outing].name.c_str(),
                s.companies[company].key, map.places[place].name.c_str(), why ? why : "nothing speaks against it");
        }
    }
    CHECK(admitted > 100 && refused > 100, "%u were let go and %u were not", admitted, refused);
}

// Whatever is drawn, at whatever hour, lies within the frame.
TEST(life_frame, no_draw_leads_past_it)
{
    const Game& game = []() -> const Game& {
        static life::Alone alone;
        static Game lived(ground(), {.seed = 23}, alone);
        lived.live(4 * day);
        return lived;
    }();
    State s = *game.state;
    u32 drawn = 0, past = 0;
    for (u32 hours = 0; hours < 24; hours += 3)
    {
        s.now = game.state->now + hours * hour;
        ask(s, game.rules(), game.map(), [&](const Life& life) {
            for (Index i = 0; i < s.companies.size(); ++i)
                for (u32 draws = 0; draws < 12; ++draws)
                {
                    s.companies[i].draws += 1;
                    const life::choice::Plan plan = life::choice::outing(life, i);
                    if (plan.outing == none8)
                        continue;
                    ++drawn;
                    past += plan.goal == none || !life::frame::may(life, i, plan.outing, plan.goal);
                }
            return true;
        });
    }
    CHECK(drawn > 200 && !past, "%u of %u draws lie outside the frame", past, drawn);
}

TEST(life_frame, an_order_passes_and_nobody_goes_by_himself)
{
    Ground closed = ground();
    closed.rules = changed(rows(), [](Rules& r) {
        for (Community& row : r.communities)
            std::ranges::fill(row.acts, May::Never);
    }).rules;
    // Nothing on the road frightens whoever is sent: a flight ends an order.
    xr_vector<Fact> census = closed.census;
    std::erase_if(census, [](const Fact& one) {
        const auto* const squad = std::get_if<fact::SquadHere>(&one.what);
        return squad && squad->family != none8;
    });
    life::Alone alone;
    Game game(closed, {.seed = 31, .hazards = false, .lines = false}, alone, &census);
    u32 journeys = 0;
    const auto count = [&](const Game& now) {
        for (const Intent& said : now.said)
            if (const auto* const go = std::get_if<intent::Go>(&said.what))
                journeys += go->outing != none8;
    };
    game.live(3 * day, count);
    CHECK(!journeys, "%u journeys nothing admits", journeys);

    // A squad of the first camp is sent to the other end of the Zone and stays there.
    const life::Map& map = *closed.map;
    const Index far = Index(map.places.size() - 5);
    u16 squad = 0xffff;
    for (const Company& c : game.state->companies)
        if (c.way == Way::Stays && c.family == none8 && c.place != none && !map.places[c.place].level && c.count > 1 &&
            !(c.flags & (CompanyFlags::Resident | CompanyFlags::Asked | CompanyFlags::Protected)))
        {
            squad = c.object;
            break;
        }
    CHECK(squad != 0xffff, "nobody is there to be sent");
    game.tell(fact::Order{.squad = squad, .place = far, .until = game.world.now() + 3 * day, .hold = true});
    bool sent = false, came = false;
    game.live(2 * day, [&](const Game& now) {
        const Index i = now.state->company_of(squad);
        if (i == none)
            return;
        const Company& c = now.state->companies[i];
        sent |= c.way == Way::Walks && c.goal == far && c.urgency == Urgency::Order;
        came |= c.way != Way::Walks && c.place == far;
    });
    CHECK(sent, "an order does not pass");
    CHECK(came || game.state->company_of(squad) == none, "it was sent and never came");
}

TEST(life_frame, whom_nobody_has_described)
{
    const Rows some = rows_of(shipped_text(), {"somebody", "somebody_else"});
    const Rules& r = *some.rules;
    CHECK(r.communities.size() == 2);
    const Community& row = r.communities[0];
    CHECK(!row.known && row.reach == life::Reach::Near && row.council == life::Council::None && !row.joins);
    for (size_t i = 0; i < r.outings.size(); ++i)
    {
        const OutingKind kind = r.outings[i].kind;
        const bool commands = kind == OutingKind::Toll || kind == OutingKind::Caravan || kind == OutingKind::Raid;
        const bool of_few = kind == OutingKind::Study || r.outings[i].name == "wander";
        CHECK((row.acts[i] == May::Never) == (commands || of_few), "%s", r.outings[i].name.c_str());
    }
    CHECK(some.squads.size() == r.squads.size());
    const life::SquadKind& kind = r.squads[squad_kind(some.squads, 0, 2)];
    CHECK(std::ranges::all_of(std::span(kind.acts).first(r.outings.size()),
        [](const May may_it) { return may_it == May::Always; }), "%s", kind.name.c_str());

    // The three stay closed to it whatever a row of its own faction would open.
    const State s = first_morning();
    const Rows open = changed(rows(), open_all);
    const Rows strangers = changed(open, [](Rules& rules) {
        for (Community& one : rules.communities)
            one.known = false;
    });
    for (const Act& act : acts_of(s, *open.rules))
    {
        const OutingKind of = open.rules->outings[act.outing].kind;
        const bool commands = of == OutingKind::Toll || of == OutingKind::Caravan || of == OutingKind::Raid;
        CHECK(may(s, *strangers.rules, act.company, act.outing, act.place) == !commands, "%s",
            open.rules->outings[act.outing].name.c_str());
    }
}

// Nobody robs or pursues somebody two steps above him unless they are three to one, and beasts respect nobody.
TEST(life_frame, respect)
{
    const State s = first_morning();
    const Rules& r = *ground().rules;
    const auto leads = [&](const Company& c) {
        const Index leader = life::companies::leader(s, c);
        return leader != none ? s32(s.people[leader].step) : -1;
    };
    u32 respected = 0;
    ask(s, r, *ground().map, [&](const Life& life) {
        for (const Company& a : s.companies)
            for (const Company& b : s.companies)
            {
                if (a.way == Way::Gone || b.way == Way::Gone)
                    continue;
                const bool people = a.family == none8 && b.family == none8;
                const bool meant = people && leads(b) >= leads(a) + 2 && a.count < 3 * b.count;
                const bool is = life::frame::respects(life, a, b);
                respected += is;
                CHECK(is == meant, "company %u and company %u", a.key, b.key);
            }
        return true;
    });
    CHECK(respected, "nobody respects anybody");
}

// Counter 23 over a run: everything that was done by itself, held against the rows by the judge.
TEST(life_frame, nothing_done_lies_outside_it)
{
    constexpr size_t runs = 3;
    Outside outside[runs];
    u32 journeys[runs]{};
    side_by_side(runs, [&](const size_t i) {
        life::Alone alone;
        Game game(ground(), {.seed = 40 + i, .people = s32(750 + 250 * i)}, alone);
        const Judge judge(ground(), *game.state);
        game.live(15 * day, [&](const Game& now) {
            worlds::judge(now, judge, outside[i]);
            for (const Intent& said : now.said)
                if (const auto* const go = std::get_if<intent::Go>(&said.what))
                    journeys[i] += go->outing != none8;
        });
    });
    for (size_t i = 0; i < runs; ++i)
        CHECK(journeys[i] > 50 && !outside[i].all(), "%u of %u: %s", outside[i].all(), journeys[i],
            outside[i].first.c_str());
}
