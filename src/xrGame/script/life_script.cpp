// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"
#include "script/life_script.h"
#include "script/callback_names.h"
#include "script/life_wishes.h"

#include "alife/alife_online_offline_group_brain.h"
#include "alife/life_evidence.h"
#include "alife/life_facts.h"
#include "alife/life_view.h"
#include "xrCore/FTimer.h"
#include "xrCore/Tuning.h"
#include "xrXms/xms_core.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrLocalization/StringTable.h"
#include "xrEngine/device.h"
#include "xrLife/Names.h"
#include "xrScriptEngine/script_engine.hpp"

#include <cmath>
#include <format>
#include <limits>

namespace LifeScript
{
namespace
{
using life::Index;
using life::none;
using life::none8;
using life::Serial;
using life::Time;
using LifeView::World;

// configs\engine\life_scripts.ltx
struct Calls
{
    u32 people, people_most, incidents, incidents_most, said, told_text;
    float told_weight;

    void Read(const Tuning::Section& in)
    {
        in(people, "people");
        in(people_most, "people_most", 0, u32(std::numeric_limits<int>::max()));
        in(incidents, "incidents");
        in(incidents_most, "incidents_most", 0, u32(std::numeric_limits<int>::max()));
        in(said, "said");
        in(told_weight, "told_weight");
        in(told_text, "told_text");
    }
};
const Tuning::Table<Calls> g_calls{"engine_life_calls"};

struct News
{
    s64 frame; // microseconds
    u32 people, mend_every;
    Time leap; // minutes of the game

    void Read(const Tuning::Section& in)
    {
        in(frame, "frame");
        in(people, "people", 1);
        in(leap, "leap", 0, life::never / 2 / life::minute);
        in(mend_every, "mend_every");
    }
};
const Tuning::Table<News> g_news{"engine_life_news"};

// ---- the book: who said what, so that it can be given back ----------------------------------------------------------

constexpr pcstr on_duty = "on_duty"; // the class of whoever the player has a matter with

struct Said // by an owner; `module` is the one his name begins with, empty when it is none of a module
{
    xr_string module;
    Time at = 0; // when it was told: a state older than that does not know it
};

struct Ordered : Said
{
    OrderOf of;
    u32 key = 0;    // of the company
    u16 squad = 0xffff;
    bool led = false; // by the fields of the squad: the life hears of it from them, and is told nothing here
};

struct Holding : Said
{
    xr_string reason;
    Serial who = life::nobody;
    life::Freedom wanted = life::Freedom::Free;
    bool duty = false;
    bool ours = false; // of duty: nobody else had him on it
};

struct Claim : Said
{
    xr_string reason, place;
};

struct Pace : Said
{
    xr_string owner;
    s32 speed = life::whole;
};

struct Book
{
    xr_vector<Ordered> orders;
    xr_vector<Holding> held;
    xr_vector<Claim> claims;
    xr_vector<Pace> speeds;    // the last one holds
    s32 speed_before = life::whole; // what the player had chosen when the first of them came
    xr_vector<std::pair<u32, xr_string>> kinds; // of the entries of modules, by the CRC an entry has
    xr_vector<LifeWishes::Wish> wishes;

    [[nodiscard]] bool empty() const
    {
        return orders.empty() && held.empty() && claims.empty() && speeds.empty() && kinds.empty() && wishes.empty();
    }
};
Book s_book;

const xr_string& module_of(const xr_string& owner)
{
    static const xr_string nothing;
    const xr_string* best = &nothing;
    for (const XMS::Module& module : XMS::Modules())
    {
        const size_t length = module.id.size();
        if (!module.disabled && length > best->size() && owner.starts_with(module.id) &&
            (owner.size() == length || !isalnum(u8(owner[length]))))
            best = &module.id;
    }
    return *best;
}

bool is_gone(const xr_string& id)
{
    if (id.empty())
        return false;
    const XMS::Module* const module = XMS::FindModule(id.c_str());
    return !module || module->disabled;
}
bool is_gone(const Said& said) { return is_gone(said.module); }

// ---- tables: the one on the top of the stack is written to ----------------------------------------------------------

void put_number(lua_State* const L, const pcstr key, const double value)
{
    lua_pushnumber(L, value);
    lua_setfield(L, -2, key);
}

// What is not there is left out, so that a script finds nil.
void put_text(lua_State* const L, const pcstr key, const pcstr value)
{
    if (!value || !*value)
        return;
    lua_pushstring(L, value);
    lua_setfield(L, -2, key);
}

void put_flag(lua_State* const L, const pcstr key, const bool value)
{
    lua_pushboolean(L, value);
    lua_setfield(L, -2, key);
}

template <size_t Count>
pcstr name_in(const pcstr (&all)[Count], const size_t at)
{
    return at < Count ? all[at] : "";
}

template <class Row>
pcstr row_name(const xr_vector<Row>& rows, const size_t at)
{
    return at < rows.size() ? rows[at].name.c_str() : "";
}

pcstr words_of(const life::Rules& rules, const u32 text)
{
    if (text >= rules.texts.size() || rules.texts[text].empty())
        return "";
    return StringTable().translate(rules.texts[text].c_str()).c_str();
}

pcstr words_of(const life::Reason reason)
{
    string128 id;
    xr_sprintf(id, "st_dead_air_x64_life_why_%s", name_in(reasons, size_t(reason)));
    return StringTable().translate(id).c_str();
}

// Seconds of the game since it was begun; what is older is below nought.
double seconds_of(const World& world, const Time at) { return double(life::read::calendar(*world.state, at)) / 1000.; }

Time moment_of(const World& world, const double seconds)
{
    if (!std::isfinite(seconds))
        return 0;
    const double at = seconds + double(world.state->clock.start - world.state->origin) / 1000.;
    return at <= 0. ? 0 : Time(std::min(at, double(life::never - 1)));
}

void put_time(lua_State* const L, const World& world, const pcstr key, const Time at)
{
    if (at && at != life::never)
        put_number(L, key, seconds_of(world, at));
}

void put_place(lua_State* const L, const World& world, const pcstr key, const Index place)
{
    put_text(L, key, row_name(world.map->places, place));
}

// Three fields: his name, his number for all time, and his object as long as he has one.
void put_who(lua_State* const L, const World& world, const pcstr key, const Serial who)
{
    if (who == life::nobody)
        return;
    const life::State& s = *world.state;
    const xr_string prefix(key);
    put_text(L, key, s.name(s.name_of(who)));
    put_number(L, (prefix + "_serial").c_str(), who);
    if (who == life::the_player)
        put_number(L, (prefix + "_id").c_str(), 0);
    else if (const Index i = s.person(who); i != none && s.people[i].object != 0xffff)
        put_number(L, (prefix + "_id").c_str(), s.people[i].object);
}

void put_position(lua_State* const L, const float x, const float y, const float z)
{
    put_number(L, "x", x);
    put_number(L, "y", y);
    put_number(L, "z", z);
}

void put_whereabouts(lua_State* const L, const World& world, const Index company)
{
    const life::read::Whereabouts where =
        life::read::where(*world.state, *world.map, *world.rules, company, LifeView::Moment());
    put_place(L, world, "place", where.place);
    if (where.from >= world.map->vertices.size())
        return;
    put_text(L, "level", row_name(world.map->levels, world.map->vertices[where.from].level));
    const Fvector at = life::read::position(*world.map, where);
    put_position(L, at.x, at.y, at.z);
}

void put_reasons(lua_State* const L, const life::Reason (&of)[3])
{
    lua_newtable(L);
    int count = 0;
    for (const life::Reason reason : of)
        if (reason != life::Reason::Base)
        {
            lua_pushstring(L, name_in(reasons, size_t(reason)));
            lua_rawseti(L, -2, ++count);
        }
    lua_setfield(L, -2, "reasons");
}

const OrderOf* order_of(const u32 key)
{
    const auto it = std::ranges::find(s_book.orders, key, &Ordered::key);
    return key && it != s_book.orders.end() ? &it->of : nullptr;
}

void put_order(lua_State* const L, const World& world, const life::Company& company)
{
    const OrderOf* const order = order_of(company.key);
    if (!order && company.urgency != life::Urgency::Order)
        return;
    lua_newtable(L);
    if (order)
    {
        put_text(L, "owner", order->owner.c_str());
        put_text(L, "purpose", order->purpose.c_str());
    }
    put_place(L, world, "to", company.goal != none ? company.goal : company.place);
    lua_setfield(L, -2, "order");
}

// ---- rows of the state ----------------------------------------------------------------------------------------------

void push_group(lua_State* const L, const World& world, const Index i)
{
    const life::State& s = *world.state;
    const life::Rules& rules = *world.rules;
    const life::Company& company = s.companies[i];
    lua_newtable(L);
    put_number(L, "key", company.key);
    if (company.object != 0xffff)
        put_number(L, "id", company.object);
    put_text(L, "community", row_name(rules.communities, company.community));
    put_text(L, "family", row_name(rules.families, company.family));
    put_text(L, "kind", row_name(rules.squads, company.kind));
    put_number(L, "count", company.count);
    if (company.family == none8)
        put_text(L, "step", name_in(life::names::steps, company.step));
    else
        put_number(L, "health", company.health / double(life::whole));

    lua_newtable(L);
    int count = 0;
    Serial leader = life::nobody;
    for (Index person = company.first; person < s.people.size(); person = s.people[person].next)
    {
        const life::Person& who = s.people[person];
        if (who.object != 0xffff)
        {
            lua_pushnumber(L, who.object);
            lua_rawseti(L, -2, ++count);
        }
        if (who.marks & life::Marks::Leads)
            leader = who.serial;
    }
    lua_setfield(L, -2, "members");
    put_who(L, world, "leader", leader);

    put_place(L, world, "home", company.home);
    put_place(L, world, "goal", company.goal);
    put_whereabouts(L, world, i);
    put_text(L, "state", name_in(ways, size_t(company.way)));
    put_text(L, "outing", row_name(rules.outings, company.outing));
    put_text(L, "urgency", name_in(urgencies, size_t(company.urgency)));
    put_time(L, world, "ends", company.way == life::Way::Stays ? company.until : 0);
    put_reasons(L, company.reasons);
    put_order(L, world, company);
    if (const u32 good = company.loads >> 24; company.loads && good < rules.goods.size())
        put_text(L, "carries", rules.goods[good].name.c_str());

    using namespace life;
    put_flag(L, "online", (company.flags & Flags::Online) != 0);
    put_flag(L, "held", company.flags & Flags::Foreign || IsLedByScript(company.object));
    put_flag(L, "protected", (company.flags & Flags::Protected) != 0);
    put_flag(L, "household", (company.flags & Flags::Household) != 0);
    put_flag(L, "newcomers", (company.flags & Flags::Stranger) != 0);
    put_flag(L, "hides", (company.flags & Flags::Hides) != 0);
    put_flag(L, "captive", (company.flags & Flags::Captive) != 0);
}

void put_character(lua_State* const L, const World& world, const life::Person& person)
{
    lua_newtable(L);
    for (u32 i = 0; i < life::Limits::traits; ++i)
        put_number(L, life::names::traits[i], person.traits[i]);
    lua_setfield(L, -2, "traits");

    // How much of each need has grown since it was met: 1 is pressing.
    const life::Rules& rules = *world.rules;
    if (person.community >= rules.communities.size() || !rules.communities[person.community].needs)
        return;
    lua_newtable(L);
    for (u32 i = 0; i < life::Limits::needs; ++i)
        put_number(L, life::names::needs[i],
            std::min(life::since(LifeView::Moment(), person.met[i]) / double(std::max(rules.needs_period[i], 1)), 1.));
    lua_setfield(L, -2, "needs");
}

void put_ties(lua_State* const L, const World& world, const life::Past& past)
{
    lua_newtable(L);
    int count = 0;
    for (const life::Tie& tie : past.ties)
    {
        if (tie.who == life::nobody)
            continue;
        lua_newtable(L);
        put_who(L, world, "who", tie.who);
        put_text(L, "kind", name_in(life::names::ties, size_t(tie.kind)));
        put_number(L, "value", tie.value);
        lua_rawseti(L, -2, ++count);
    }
    lua_setfield(L, -2, "ties");
}

void put_memories(lua_State* const L, const World& world, const life::Past& past)
{
    lua_newtable(L);
    int count = 0;
    for (const life::Memory& memory : past.memories)
    {
        const life::Entry* const entry = memory.entry ? world.state->entry(memory.entry) : nullptr;
        if (!entry)
            continue;
        lua_newtable(L);
        put_number(L, "number", entry->number);
        put_text(L, "kind", name_in(life::names::entries, size_t(entry->kind)));
        put_text(L, "part", name_in(life::names::parts, memory.part));
        put_time(L, world, "time", entry->time);
        lua_rawseti(L, -2, ++count);
    }
    lua_setfield(L, -2, "memories");
}

void put_counts(lua_State* const L, const life::Past& past)
{
    const u16 counts[]{past.people, past.beasts, past.artefacts, past.outings, past.wounds, past.saved, past.places};
    static_assert(std::size(counts) == std::size(life::names::tallies));
    lua_newtable(L);
    for (size_t i = 0; i < std::size(counts); ++i)
        put_number(L, life::names::tallies[i], counts[i]);
    lua_setfield(L, -2, "counts");
}

void push_person(lua_State* const L, const World& world, const Index i)
{
    using namespace life;
    const State& s = *world.state;
    const Rules& rules = *world.rules;
    const Person& person = s.people[i];
    const Past& past = s.pasts[i];
    lua_newtable(L);
    put_number(L, "serial", person.serial);
    if (person.object != 0xffff)
        put_number(L, "id", person.object);
    put_text(L, "name", s.name(past.name));
    put_text(L, "profile", s.name(past.profile));
    put_text(L, "community", row_name(rules.communities, person.community));
    put_text(L, "calling", row_name(rules.callings, person.calling));
    put_text(L, "class", name_in(freedoms, size_t(person.freedom)));
    put_number(L, "rank", person.rank);
    put_text(L, "step", name_in(names::steps, person.step));
    put_number(L, "health", person.health / 100.);
    put_number(L, "money", person.purse);

    const bool wounded = person.wounded(LifeView::Moment());
    put_flag(L, "wounded", wounded);
    put_time(L, world, "heals", wounded ? person.well : 0);
    put_flag(L, "leads", (person.marks & Marks::Leads) != 0);
    put_flag(L, "on_duty", (person.marks & Marks::OnDuty) != 0);
    put_flag(L, "service", (person.marks & Marks::Service) != 0);
    put_flag(L, "radio", (person.marks & Marks::Radio) != 0);
    put_flag(L, "online", (person.marks & Marks::Online) != 0);

    put_text(L, "activity", row_name(rules.activities, person.activity));
    if (person.activity != none8)
    {
        put_time(L, world, "since", person.from);
        put_time(L, world, "ends", person.until);
    }
    if (person.seat < world.map->seats.size())
        put_text(L, "seat", name_in(seats, size_t(world.map->seats[person.seat].kind)));
    put_place(L, world, "home", person.home);
    if (person.company < s.companies.size())
    {
        const Company& company = s.companies[person.company];
        if (company.object != 0xffff)
            put_number(L, "squad", company.object);
        put_text(L, "outing", row_name(rules.outings, company.outing));
        put_place(L, world, "goal", company.goal);
        put_whereabouts(L, world, person.company);
    }

    put_character(L, world, person);
    put_ties(L, world, past);
    put_memories(L, world, past);
    put_counts(L, past);
    put_time(L, world, "entered", past.entered);
    put_place(L, world, "came_by", past.came_by);
    put_text(L, "origin", row_name(rules.origins, past.origin));
    put_text(L, "dream", row_name(rules.dreams, past.dream));
}

void push_player(lua_State* const L, const World& world)
{
    const life::Player& player = world.state->player;
    lua_newtable(L);
    put_number(L, "serial", life::the_player);
    put_number(L, "id", 0);
    put_flag(L, "player", true);
    put_text(L, "community", row_name(world.rules->communities, player.community));
    put_text(L, "step", name_in(life::names::steps, player.step));
    put_place(L, world, "place", player.place);
    put_text(L, "level", row_name(world.map->levels, player.level));
}

void put_kinds(lua_State* const L, const u16 kinds)
{
    lua_newtable(L);
    for (size_t bit = 0; bit < std::size(life::names::places); ++bit)
        if (kinds >> bit & 1)
            put_flag(L, life::names::places[bit], true);
    lua_setfield(L, -2, "kinds");
}

void put_seats(lua_State* const L, const World& world, const life::Place& place)
{
    u32 taken[size_t(life::SeatKind::Count)]{};
    for (u32 seat = place.first_seat; seat < place.first_seat + place.seats; ++seat)
        if (seat < world.state->seats.size() && world.state->seats[seat] != life::nobody)
            ++taken[size_t(world.map->seats[seat].kind)];
    lua_newtable(L);
    for (size_t kind = 0; kind < std::size(taken); ++kind)
    {
        if (!place.seats_of[kind])
            continue;
        lua_newtable(L);
        put_number(L, "all", place.seats_of[kind]);
        put_number(L, "taken", taken[kind]);
        lua_setfield(L, -2, seats[kind]);
    }
    lua_setfield(L, -2, "seats");
}

void put_groups(lua_State* const L, const World& world, const Index place)
{
    lua_newtable(L);
    int count = 0;
    for (const life::Company& company : world.state->companies)
        if (company.key && company.way != life::Way::Gone && company.place == place && company.object != 0xffff)
        {
            lua_pushnumber(L, company.object);
            lua_rawseti(L, -2, ++count);
        }
    lua_setfield(L, -2, "groups");
}

void push_place(lua_State* const L, const World& world, const Index i)
{
    using namespace life;
    const State& s = *world.state;
    const Place& place = world.map->places[i];
    const PlaceState& now = s.places[i];
    lua_newtable(L);
    put_text(L, "name", place.name.c_str());
    if (place.object != 0xffff)
        put_number(L, "id", place.object);
    put_text(L, "level", row_name(world.map->levels, place.level));
    put_text(L, "region", row_name(world.map->regions, place.region));
    put_position(L, place.x, place.y, place.z);
    put_kinds(L, place.kinds);
    put_number(L, "room", place.room);
    put_flag(L, "can_fall", place.can_fall);

    put_text(L, "owner", row_name(world.rules->communities, now.owner));
    put_text(L, "first_owner", row_name(world.rules->communities, now.first_owner));
    put_number(L, "garrison", now.garrison);
    put_number(L, "stay", now.stay);
    put_number(L, "coming", now.coming);
    put_number(L, "beasts", now.beasts);
    put_number(L, "artefacts", now.stock / 10);
    put_number(L, "fear", read::fear(s, *world.rules, i, LifeView::Moment()) / double(whole));
    put_number(L, "attacks", now.trouble);
    put_time(L, world, "changed", now.changed);
    put_time(L, world, "cleared", now.cleared);
    put_flag(L, "told", place.told || now.flags & PlaceFlags::Told);
    put_flag(L, "closed", (now.flags & PlaceFlags::Closed) != 0);
    put_flag(L, "claimed", (now.flags & PlaceFlags::Claimed) != 0);
    put_groups(L, world, i);
    put_seats(L, world, place);

    const auto store = std::ranges::find(s.stores, i, &Store::place);
    if (store == s.stores.end())
        return;
    // Of each good the days it lasts, and how well the base is supplied: 1 as it is meant to be.
    lua_newtable(L);
    for (u32 good = 0; good < Limits::goods; ++good)
    {
        lua_newtable(L);
        put_number(L, "days", store->days[good] / double(whole));
        put_number(L, "supply", store->index[good] / double(whole));
        put_flag(L, "ordered", (store->ordered >> good & 1) != 0);
        lua_setfield(L, -2, names::goods[good]);
    }
    lua_setfield(L, -2, "store");
}

void put_campaign(lua_State* const L, const World& world, const life::Campaign& war)
{
    lua_newtable(L);
    put_text(L, "against", row_name(world.rules->communities, war.defender));
    put_text(L, "stage", name_in(stages, size_t(war.stage)));
    put_place(L, world, "stake", war.stake);
    put_place(L, world, "base", war.base);
    put_number(L, "morale", war.morale / double(life::whole));
    put_number(L, "tries", war.tries);
    put_time(L, world, "began", war.began);
    put_time(L, world, "next", war.next);
    lua_setfield(L, -2, "campaign");
}

bool is_on(const life::Campaign& war)
{
    return war.defender != none8 && (war.stage != life::WarStage::None || war.stake != none);
}

void push_faction(lua_State* const L, const World& world, const u8 community)
{
    using namespace life;
    const State& s = *world.state;
    const Rules& rules = *world.rules;
    const read::Faction counts = read::faction(s, *world.map, community);
    lua_newtable(L);
    put_text(L, "name", rules.communities[community].name.c_str());
    put_number(L, "people", counts.people);
    put_number(L, "squads", counts.companies);
    put_number(L, "places", counts.places);
    put_number(L, "bases", counts.bases);
    if (community < s.populations.size())
        put_number(L, "people_at_start", s.populations[community].start);
    if (community < s.campaigns.size() && is_on(s.campaigns[community]))
        put_campaign(L, world, s.campaigns[community]);

    lua_newtable(L);
    int count = 0;
    for (size_t other = 0; other < s.campaigns.size(); ++other)
        if (is_on(s.campaigns[other]) && s.campaigns[other].defender == community)
        {
            lua_pushstring(L, row_name(rules.communities, other));
            lua_rawseti(L, -2, ++count);
        }
    lua_setfield(L, -2, "attacked_by");

    lua_newtable(L);
    const size_t communities = rules.communities.size();
    for (size_t other = 0; other < communities && s.relations.size() == communities * communities; ++other)
    {
        if (other == community)
            continue;
        const Relation& relation = s.relations[size_t(community) * communities + other];
        lua_newtable(L);
        put_number(L, "value", relation.value);
        put_text(L, "kind", name_in(pairs, size_t(rules.pair(community, u8(other)).kind)));
        put_time(L, world, "truce_until", relation.truce > LifeView::Moment() ? relation.truce : 0);
        lua_setfield(L, -2, rules.communities[other].name.c_str());
    }
    lua_setfield(L, -2, "relations");
}

void push_nest(lua_State* const L, const World& world, const Index i)
{
    using namespace life;
    const State& s = *world.state;
    const Rules& rules = *world.rules;
    const Place& place = world.map->places[i];
    lua_newtable(L);
    put_text(L, "place", place.name.c_str());
    put_text(L, "level", row_name(world.map->levels, place.level));
    put_text(L, "region", row_name(world.map->regions, place.region));
    put_time(L, world, "cleared", s.places[i].cleared);

    lua_newtable(L);
    int count = 0;
    for (Index pack = 0; pack < s.companies.size(); ++pack)
        if (const Company& company = s.companies[pack];
            company.key && company.way != Way::Gone && company.family != none8 && company.place == i)
        {
            push_group(L, world, pack);
            lua_rawseti(L, -2, ++count);
        }
    lua_setfield(L, -2, "packs");

    lua_newtable(L);
    count = 0;
    for (size_t family = 0; family < rules.families.size(); ++family)
        if (s.line(rules, i, u32(rules.communities.size() + family)))
        {
            lua_pushstring(L, rules.families[family].name.c_str());
            lua_rawseti(L, -2, ++count);
        }
    lua_setfield(L, -2, "admits");

    // What the region feeds, by families: packs that live there, those it has room for, and those it began with.
    lua_newtable(L);
    const size_t first = size_t(place.region) * rules.families.size();
    for (size_t family = 0; place.region != none && family < rules.families.size(); ++family)
    {
        if (first + family >= s.accounts.size())
            break;
        const Account& account = s.accounts[first + family];
        if (!account.alive && !account.quota && !account.start)
            continue;
        lua_newtable(L);
        put_number(L, "packs", account.alive);
        put_number(L, "room", account.quota);
        put_number(L, "at_start", account.start);
        lua_setfield(L, -2, rules.families[family].name.c_str());
    }
    lua_setfield(L, -2, "accounts");
}

void put_about(lua_State* const L, const World& world, const life::Entry& entry)
{
    using namespace life;
    const Rules& rules = *world.rules;
    if (entry.flags & EntryFlags::Beasts)
        return put_text(L, "family", row_name(rules.families, entry.about));
    if (entry.flags & EntryFlags::Community)
        return put_text(L, "community", row_name(rules.communities, entry.about));
    if (entry.flags & EntryFlags::Company)
    {
        const Index i = world.state->company_keyed(entry.about);
        if (i == none)
            return;
        const Company& company = world.state->companies[i];
        put_text(L, "community", row_name(rules.communities, company.community));
        put_text(L, "family", row_name(rules.families, company.family));
        if (company.object != 0xffff)
            put_number(L, "squad", company.object);
        return;
    }
    switch (entry.kind)
    {
    case EntryKind::Robbed:
    case EntryKind::Ordered:
    case EntryKind::Delivered:
    case EntryKind::CaravanLost: return put_text(L, "good", name_in(names::goods, entry.about));
    case EntryKind::Told: return put_text(L, "text", world.state->name(entry.about));
    default: return;
    }
}

const xr_string* told_kind(const life::Entry& entry)
{
    const auto it = std::ranges::find(s_book.kinds, u32(entry.amount), &std::pair<u32, xr_string>::first);
    return entry.kind == life::EntryKind::Told && it != s_book.kinds.end() ? &it->second : nullptr;
}

void push_incident(lua_State* const L, const World& world, const life::Entry& entry)
{
    const life::Map& map = *world.map;
    lua_newtable(L);
    put_number(L, "number", entry.number);
    put_time(L, world, "time", entry.time);
    put_text(L, "kind", name_in(life::names::entries, size_t(entry.kind)));
    if (const xr_string* const kind = told_kind(entry))
        put_text(L, "told", kind->c_str());
    put_text(L, "cause", name_in(causes, size_t(entry.cause)));
    put_number(L, "weight", entry.weight);
    put_who(L, world, "who", entry.who);
    put_who(L, world, "whom", entry.whom);
    put_about(L, world, entry);
    if (entry.kind != life::EntryKind::Told)
        put_number(L, "amount", entry.amount);
    put_flag(L, "seen", (entry.flags & life::EntryFlags::Seen) != 0);
    if (entry.place < map.places.size())
    {
        const life::Place& place = map.places[entry.place];
        put_text(L, "place", place.name.c_str());
        put_text(L, "level", row_name(map.levels, place.level));
        put_position(L, place.x, place.y, place.z);
    }
    else if (entry.vertex < map.vertices.size())
    {
        const life::Vertex& vertex = map.vertices[entry.vertex];
        put_text(L, "level", row_name(map.levels, vertex.level));
        put_position(L, vertex.x, vertex.y, vertex.z);
    }
}

// The text of a line is made by whoever knows the stories: life_engine.air_line, of src/xrGame/run/life_air.cpp.
void put_line(lua_State* const L, const u32 number)
{
    const int row = lua_gettop(L);
    lua_getglobal(L, "life_engine");
    if (lua_istable(L, -1))
    {
        lua_getfield(L, -1, "air_line");
        if (lua_isfunction(L, -1))
        {
            lua_pushnumber(L, number);
            if (!lua_pcall(L, 1, 1, 0) && lua_istable(L, -1))
            {
                lua_getfield(L, -1, "text");
                if (lua_type(L, -1) == LUA_TSTRING)
                {
                    lua_setfield(L, row, "text");
                    lua_settop(L, row);
                    return;
                }
            }
        }
    }
    lua_settop(L, row);
}

void push_said(lua_State* const L, const World& world, const life::Said& said)
{
    lua_newtable(L);
    put_number(L, "number", said.number);
    put_time(L, world, "time", said.time);
    put_number(L, "talk", said.talk);
    put_who(L, world, "who", said.who);
    put_who(L, world, "to", said.to);
    if (const Index i = world.state->person(said.who); i != none)
        put_text(L, "community", row_name(world.rules->communities, world.state->people[i].community));
    put_text(L, "channel", row_name(world.rules->communities, said.channel));
    put_place(L, world, "place", said.place);
    put_flag(L, "direct", said.direct);
    put_line(L, said.number);
}

// ---- arguments: a wrong one is no error, whoever is not known is answered with nil ----------------------------------

constexpr u32 no_number = ~0u;

u32 number_at(lua_State* const L, const int at)
{
    if (lua_type(L, at) != LUA_TNUMBER)
        return no_number;
    const double value = lua_tonumber(L, at);
    return value >= 0. && value < double(no_number) ? u32(value) : no_number;
}

// The field of a table pushed on the stack; nil when it is no table.
void push_field(lua_State* const L, const int at, const pcstr key)
{
    if (!lua_istable(L, at))
        return lua_pushnil(L);
    lua_pushstring(L, key);
    lua_rawget(L, at);
}

u32 number_in(lua_State* const L, const int at, const pcstr key)
{
    push_field(L, at, key);
    const u32 value = number_at(L, lua_gettop(L));
    lua_pop(L, 1);
    return value;
}

double real_in(lua_State* const L, const int at, const pcstr key, const double missing)
{
    push_field(L, at, key);
    const double value = lua_type(L, -1) == LUA_TNUMBER ? lua_tonumber(L, -1) : missing;
    lua_pop(L, 1);
    return std::isfinite(value) ? value : missing;
}

xr_string text_at(lua_State* const L, const int at)
{
    return lua_type(L, at) == LUA_TSTRING ? xr_string(lua_tostring(L, at)) : xr_string();
}

xr_string text_in(lua_State* const L, const int at, const pcstr key)
{
    push_field(L, at, key);
    xr_string value = text_at(L, lua_gettop(L));
    lua_pop(L, 1);
    return value;
}

bool truth_in(lua_State* const L, const int at, const pcstr key)
{
    push_field(L, at, key);
    const bool value = lua_toboolean(L, -1) != 0;
    lua_pop(L, 1);
    return value;
}

bool has(lua_State* const L, const int at, const pcstr key)
{
    push_field(L, at, key);
    const bool given = !lua_isnil(L, -1);
    lua_pop(L, 1);
    return given;
}

// An object's number, or a table with `serial` or `id`: what was answered may be asked about again.
Serial serial_at(lua_State* const L, const int at, const World& world)
{
    u32 object = number_at(L, at);
    if (lua_istable(L, at))
    {
        if (const u32 serial = number_in(L, at, "serial"); serial != no_number)
            return serial;
        object = number_in(L, at, "id");
    }
    if (!object)
        return life::the_player;
    const Index i = object < 0xffff ? world.state->person_of(u16(object)) : none;
    return i == none ? life::nobody : world.state->people[i].serial;
}

Index company_at(lua_State* const L, const int at, const World& world)
{
    u32 object = number_at(L, at);
    if (lua_istable(L, at))
    {
        if (const u32 key = number_in(L, at, "key"); key != no_number && key)
            return world.state->company_keyed(key);
        object = number_in(L, at, "id");
    }
    return object < 0xffff ? world.state->company_of(u16(object)) : none;
}

Index place_at(lua_State* const L, const int at, const World& world)
{
    if (lua_type(L, at) == LUA_TSTRING)
        return world.map->place_named(lua_tostring(L, at));
    const u32 object = lua_istable(L, at) ? number_in(L, at, "id") : number_at(L, at);
    return object < 0xffff ? world.map->place_of(u16(object)) : none;
}

Index place_in(lua_State* const L, const int at, const pcstr key, const World& world)
{
    push_field(L, at, key);
    const Index place = place_at(L, lua_gettop(L), world);
    lua_pop(L, 1);
    return place;
}

template <class Row>
u8 row_at(const xr_vector<Row>& rows, const xr_string& name)
{
    const auto it = std::ranges::find(rows, name, &Row::name);
    return it == rows.end() ? none8 : u8(it - rows.begin());
}

// The names of the questions a filter asks: one string, or a list of them.
xr_vector<xr_string> list_in(lua_State* const L, const int at, const pcstr key)
{
    xr_vector<xr_string> names;
    push_field(L, at, key);
    const int list = lua_gettop(L);
    if (lua_type(L, list) == LUA_TSTRING)
        names.push_back(lua_tostring(L, list));
    else if (lua_istable(L, list))
        for (int i = 1;; ++i)
        {
            lua_rawgeti(L, list, i);
            if (lua_type(L, -1) != LUA_TSTRING)
                break;
            names.push_back(lua_tostring(L, -1));
            lua_pop(L, 1);
        }
    lua_settop(L, list - 1);
    return names;
}

int refused(lua_State* const L, const pcstr function, const pcstr why)
{
    Msg("! xms.life.%s: %s", function, why);
    lua_pushboolean(L, false);
    return 1;
}

int answered(lua_State* const L, const bool value)
{
    lua_pushboolean(L, value);
    return 1;
}

// ---- questions ------------------------------------------------------------------------------------------------------

int person(lua_State* const L)
{
    lua_settop(L, 1);
    const World world = LifeView::Now();
    const Serial who = world ? serial_at(L, 1, world) : life::nobody;
    if (who == life::nobody)
        return 0;
    if (who == life::the_player)
        push_player(L, world);
    else if (const Index i = world.state->person(who); i != none)
        push_person(L, world, i);
    else if (const life::Departed* const was = world.state->gone(who))
    {
        lua_newtable(L);
        put_number(L, "serial", was->serial);
        put_text(L, "name", world.state->name(was->name));
        put_flag(L, "gone", true);
        put_number(L, "incident", was->entry);
    }
    else
        return 0;
    return 1;
}

int people(lua_State* const L)
{
    lua_settop(L, 1);
    const World world = LifeView::Now();
    if (!world)
        return 0;
    const life::State& s = *world.state;
    const life::Rules& rules = *world.rules;
    const xr_string community = text_in(L, 1, "community"), calling = text_in(L, 1, "calling"),
                    level = text_in(L, 1, "level"), freedom = text_in(L, 1, "class"), step = text_in(L, 1, "step");
    const bool of_place = has(L, 1, "place");
    const Index place = of_place ? place_in(L, 1, "place", world) : none;
    const u32 asked = number_in(L, 1, "limit");
    const int most = int(std::min(asked == no_number ? g_calls->people : asked, g_calls->people_most));

    const auto is = [](const xr_string& wanted, const pcstr has_it) { return wanted.empty() || wanted == has_it; };
    lua_newtable(L);
    int count = 0;
    for (Index i = 0; i < s.people.size() && count < most; ++i)
    {
        const life::Person& who = s.people[i];
        if (!who.alive() || !is(community, row_name(rules.communities, who.community)) ||
            !is(calling, row_name(rules.callings, who.calling)) ||
            !is(freedom, name_in(freedoms, size_t(who.freedom))) ||
            !is(step, name_in(life::names::steps, who.step)))
            continue;
        const life::Company* const company = who.company < s.companies.size() ? &s.companies[who.company] : nullptr;
        if (of_place && (place == none || !company || company->place != place))
            continue;
        if (!level.empty() &&
            (!company || company->vertex >= world.map->vertices.size() ||
                level != row_name(world.map->levels, world.map->vertices[company->vertex].level)))
            continue;
        push_person(L, world, i);
        lua_rawseti(L, -2, ++count);
    }
    return 1;
}

int group(lua_State* const L)
{
    lua_settop(L, 1);
    const World world = LifeView::Now();
    const Index i = world ? company_at(L, 1, world) : none;
    if (i == none)
        return 0;
    push_group(L, world, i);
    return 1;
}

int place(lua_State* const L)
{
    lua_settop(L, 1);
    const World world = LifeView::Now();
    const Index i = world ? place_at(L, 1, world) : none;
    if (i >= (world ? world.state->places.size() : 0))
        return 0;
    push_place(L, world, i);
    if (const xr_string by = Claimed(world.map->places[i].name); !by.empty())
        put_text(L, "claimed_by", by.c_str());
    return 1;
}

int faction(lua_State* const L)
{
    lua_settop(L, 1);
    const World world = LifeView::Now();
    const u8 community = world ? row_at(world.rules->communities, text_at(L, 1)) : none8;
    if (community == none8)
        return 0;
    push_faction(L, world, community);
    return 1;
}

int nest(lua_State* const L)
{
    lua_settop(L, 1);
    const World world = LifeView::Now();
    const Index i = world ? place_at(L, 1, world) : none;
    if (i >= (world ? world.state->places.size() : 0))
        return 0;
    push_nest(L, world, i);
    return 1;
}

// Whom or what a filter of the journal names: somebody, or a community or a family by its name.
struct About
{
    bool asked = false;
    Serial who = life::nobody;
    u8 community = none8, family = none8;

    [[nodiscard]] bool operator()(const life::State& s, const life::Entry& entry) const
    {
        if (!asked)
            return true;
        if (who != life::nobody)
            return entry.who == who || entry.whom == who;
        u32 its_community = none8, its_family = none8;
        if (entry.flags & life::EntryFlags::Beasts)
            its_family = entry.about;
        else if (entry.flags & life::EntryFlags::Community)
            its_community = entry.about;
        else if (entry.flags & life::EntryFlags::Company)
            if (const Index i = s.company_keyed(entry.about); i != none)
                its_community = s.companies[i].community, its_family = s.companies[i].family;
        const auto of_community = [&](const Serial one) {
            const Index i = s.person(one);
            return i != none && s.people[i].community == community;
        };
        return (family != none8 && its_family == family) ||
            (community != none8 && (its_community == community || of_community(entry.who) || of_community(entry.whom)));
    }
};

About about_in(lua_State* const L, const int at, const World& world)
{
    About about;
    push_field(L, at, "about");
    const int value = lua_gettop(L);
    about.asked = !lua_isnil(L, value);
    if (const xr_string name = text_at(L, value); !name.empty())
    {
        about.community = row_at(world.rules->communities, name);
        about.family = row_at(world.rules->families, name);
    }
    else if (about.asked)
        about.who = serial_at(L, value, world);
    lua_pop(L, 1);
    return about;
}

int incidents(lua_State* const L)
{
    lua_settop(L, 1);
    const World world = LifeView::Now();
    if (!world)
        return 0;
    const life::State& s = *world.state;
    const bool of_time = has(L, 1, "since"), of_place = has(L, 1, "place");
    const Time since = of_time ? moment_of(world, real_in(L, 1, "since", 0.)) : 0;
    const u32 after = number_in(L, 1, "after");
    const Index at = of_place ? place_in(L, 1, "place", world) : none;
    const About about = about_in(L, 1, world);
    const u32 asked = number_in(L, 1, "limit");
    const int most = int(std::min(asked == no_number ? g_calls->incidents : asked, g_calls->incidents_most));
    // A kind of the life, or one a module has told.
    u64 kinds = 0;
    xr_vector<u32> told;
    const xr_vector<xr_string> names = list_in(L, 1, "kind");
    for (const xr_string& name : names)
        if (const u8 kind = life::names::find(life::names::entries, name); kind != none8)
            kinds |= u64(1) << kind;
        else
            told.push_back(crc32(name.c_str(), u32(name.size())));

    lua_newtable(L);
    int count = 0;
    for (auto entry = s.journal.rbegin(); entry != s.journal.rend() && count < most; ++entry)
    {
        if (entry->time < since || (after != no_number && entry->number <= after))
            break;
        if (of_place && (at == none || entry->place != at))
            continue;
        if (!names.empty() && !(kinds >> size_t(entry->kind) & 1) &&
            (entry->kind != life::EntryKind::Told || !std::ranges::contains(told, u32(entry->amount))))
            continue;
        if (!about(s, *entry))
            continue;
        push_incident(L, world, *entry);
        lua_rawseti(L, -2, ++count);
    }
    return 1;
}

// Why he, or the squad, is where he is: what was chosen last, and the three reasons that weighed most, in words.
int why(lua_State* const L)
{
    lua_settop(L, 1);
    const World world = LifeView::Now();
    if (!world)
        return 0;
    const life::State& s = *world.state;
    const life::Rules& rules = *world.rules;
    const Index who = s.person(serial_at(L, 1, world));
    const Index company = who != none ? s.people[who].company : company_at(L, 1, world);
    if (who == none && company == none)
        return 0;

    life::read::Purpose purpose;
    if (who != none)
        purpose = life::read::purpose(s, rules, who);
    else
    {
        const life::Company& of = s.companies[company];
        purpose.place = of.goal != none ? of.goal : of.place;
        purpose.outing = of.outing;
        purpose.say = of.outing < rules.outings.size() ? rules.outings[of.outing].say : 0;
        std::ranges::copy(of.reasons, purpose.reasons);
    }
    lua_newtable(L);
    put_text(L, "outing", row_name(rules.outings, purpose.outing));
    put_text(L, "activity", row_name(rules.activities, purpose.activity));
    put_place(L, world, "to", purpose.place);
    put_text(L, "text", words_of(rules, purpose.say));
    if (company < s.companies.size())
    {
        put_text(L, "urgency", name_in(urgencies, size_t(s.companies[company].urgency)));
        put_order(L, world, s.companies[company]);
    }
    lua_newtable(L);
    int count = 0;
    for (const life::Reason reason : purpose.reasons)
    {
        if (reason == life::Reason::Base)
            continue;
        lua_newtable(L);
        put_text(L, "name", name_in(reasons, size_t(reason)));
        put_text(L, "text", words_of(reason));
        lua_rawseti(L, -2, ++count);
    }
    lua_setfield(L, -2, "reasons");
    return 1;
}

// ---- the clock ------------------------------------------------------------------------------------------------------

constexpr double milliseconds_of_day = 1000. * life::day;

int now(lua_State* const L)
{
    const World world = LifeView::Now();
    if (!world)
        return 0;
    lua_pushnumber(L, seconds_of(world, LifeView::Moment()));
    return 1;
}

// In days; of the Zone, or of a region by its name.
int age(lua_State* const L)
{
    lua_settop(L, 1);
    const World world = LifeView::Now();
    if (!world)
        return 0;
    if (lua_isnil(L, 1))
    {
        lua_pushnumber(L, double(LifeView::Age()) / milliseconds_of_day);
        return 1;
    }
    const auto region = std::ranges::find(world.map->regions, text_at(L, 1), &life::Region::name);
    if (region == world.map->regions.end())
        return 0;
    lua_pushnumber(L,
        life::read::age(*world.state, *world.rules, Index(region - world.map->regions.begin())) / double(life::whole));
    return 1;
}

int clock_now(lua_State* const L)
{
    const World world = LifeView::Now();
    if (!world)
        return 0;
    const life::Clock& dial = world.state->clock;
    lua_newtable(L);
    put_number(L, "age", double(LifeView::Age()) / milliseconds_of_day);
    put_number(L, "speed", dial.speed / double(life::whole));
    put_number(L, "ceiling", dial.ceiling);
    put_text(L, "owner", SpeedOwner().c_str());
    return 1;
}

int speed_owner(lua_State* const L)
{
    if (SpeedOwner().empty())
        return 0;
    lua_pushstring(L, SpeedOwner().c_str());
    return 1;
}

// set_speed(speed, owner) holds it, set_speed(nil, owner) gives it back; without an owner it is what the player's own
// choice would be, and nothing while somebody holds it.
int set_speed(lua_State* const L)
{
    lua_settop(L, 2);
    const World world = LifeView::Now();
    if (!world)
        return 0;
    const xr_string owner = text_at(L, 2);
    xr_vector<Pace>& speeds = s_book.speeds;
    const auto mine = std::ranges::find(speeds, owner, &Pace::owner);
    if (lua_isnil(L, 1))
    {
        if (owner.empty() || mine == speeds.end())
            return answered(L, false);
        speeds.erase(mine);
        LifeFacts::Tell(life::fact::Speed{speeds.empty() ? s_book.speed_before : speeds.back().speed});
        return answered(L, true);
    }
    const double asked = lua_type(L, 1) == LUA_TNUMBER ? lua_tonumber(L, 1) : -1.;
    if (!(asked >= 0.) || !std::isfinite(asked))
        return refused(L, "set_speed", "a speed is a number, 0 or more");
    const s32 speed = s32(std::lround(std::min(asked * life::whole, double(life::g_bounds->fastest))));
    if (owner.empty())
    {
        if (!speeds.empty())
            return answered(L, false);
        LifeFacts::Tell(life::fact::Speed{speed});
        return answered(L, true);
    }
    if (speeds.empty())
        s_book.speed_before = LifeFacts::SpeedToBe(*world.state);
    else if (mine != speeds.end())
        speeds.erase(mine);
    Pace& pace = speeds.emplace_back();
    pace.module = module_of(owner);
    pace.at = LifeView::Moment();
    pace.owner = owner;
    pace.speed = speed;
    LifeFacts::Tell(life::fact::Speed{speed});
    return answered(L, true);
}

int add_days(lua_State* const L)
{
    lua_settop(L, 1);
    if (!LifeView::Now())
        return 0;
    constexpr double most = 1000000.;
    const double days = lua_type(L, 1) == LUA_TNUMBER ? lua_tonumber(L, 1) : 0.;
    if (!std::isfinite(days) || days == 0.)
        return answered(L, false);
    LifeFacts::Tell(life::fact::AddAge{s32(std::lround(std::clamp(days, -most, most) * life::whole))});
    return answered(L, true);
}

// Days past which the Zone grows no worse, 0 for none; nil gives the one of the data back.
int set_ceiling(lua_State* const L)
{
    lua_settop(L, 1);
    const World world = LifeView::Now();
    if (!world)
        return 0;
    const u32 days = lua_isnil(L, 1) ? u32(std::max(world.rules->zone.ceiling_days, 0)) : number_at(L, 1);
    if (days == no_number)
        return refused(L, "set_ceiling", "a ceiling is a number of days, 0 for none");
    LifeFacts::Tell(life::fact::Ceiling{s32(std::min(days, 1000000u))});
    return answered(L, true);
}

// ---- orders ---------------------------------------------------------------------------------------------------------

bool is_name(const xr_string& name)
{
    return !name.empty() && name.size() <= 128 && std::ranges::none_of(name, [](const char c) { return u8(c) < ' '; });
}

u32 mark_of(const xr_string& owner) { return crc32(owner.c_str(), u32(owner.size())); }

void let_go(const Ordered& order)
{
    if (!order.led)
        LifeFacts::Tell(life::fact::Order{.squad = order.squad, .owner = mark_of(order.of.owner)});
}

int order(lua_State* const L)
{
    lua_settop(L, 2);
    const World world = LifeView::Now();
    const Index i = world ? company_at(L, 1, world) : none;
    if (i == none)
        return 0;
    const life::Company& company = world.state->companies[i];
    const xr_string owner = text_in(L, 2, "owner");
    if (!is_name(owner))
        return refused(L, "order", "an order needs an owner, the name it is given back by");
    const Index to = place_in(L, 2, "to", world);
    const bool led = truth_in(L, 2, "led") || IsLedByScript(company.object);
    if ((to == none && !led) || company.object == 0xffff)
        return 0;

    Ordered given;
    given.module = module_of(owner);
    given.at = LifeView::Moment();
    given.of = {owner, text_in(L, 2, "purpose")};
    given.key = company.key;
    given.squad = company.object;
    given.led = led;
    if (!given.led)
    {
        const Time until = has(L, 2, "ends") ? moment_of(world, real_in(L, 2, "ends", 0.)) : 0;
        if (has(L, 2, "ends") && until <= LifeView::Moment())
            return answered(L, false);
        LifeFacts::Tell(life::fact::Order{.squad = given.squad, .place = to, .until = until,
            .hold = truth_in(L, 2, "hold"), .owner = mark_of(owner)});
    }
    // Of two the last one stands: who gave the first has lost it.
    std::erase_if(s_book.orders, [&](const Ordered& before) { return before.key == given.key; });
    s_book.orders.push_back(std::move(given));
    return answered(L, true);
}

int release(lua_State* const L)
{
    lua_settop(L, 2);
    const World world = LifeView::Now();
    if (!world)
        return 0;
    const Index i = company_at(L, 1, world);
    const u32 key = i == none ? 0 : world.state->companies[i].key, squad = number_at(L, 1);
    const xr_string owner = text_at(L, 2);
    const auto mine = std::ranges::find_if(s_book.orders, [&](const Ordered& given) {
        return (key ? given.key == key : given.squad == squad) && given.of.owner == owner;
    });
    if (mine == s_book.orders.end())
        return answered(L, false);
    if (key)
        let_go(*mine);
    s_book.orders.erase(mine);
    return answered(L, true);
}

// ---- who is kept, what is claimed -----------------------------------------------------------------------------------

// The strictest class anybody asks for him; what follows from what he is stands in the core.
life::Freedom wanted_for(const Serial who, bool& asked)
{
    life::Freedom wanted = life::Freedom::Free;
    asked = false;
    for (const Holding& held : s_book.held)
        if (held.who == who && !held.duty)
            wanted = std::max(wanted, held.wanted), asked = true;
    return wanted;
}

void tell_class(const World& world, const Serial who)
{
    const Index i = world.state->person(who);
    if (i == none || world.state->people[i].object == 0xffff)
        return;
    bool asked = false;
    const life::Freedom wanted = wanted_for(who, asked);
    LifeFacts::Tell(life::fact::Keep{.object = world.state->people[i].object, .freedom = wanted, .set = asked});
}

void tell_duty(const World& world, const Serial who, const bool set)
{
    if (const Index i = world.state->person(who); i != none && world.state->people[i].object != 0xffff)
        LifeFacts::Tell(life::fact::Keep{.object = world.state->people[i].object, .set = set, .duty = true});
}


int keep(lua_State* const L)
{
    lua_settop(L, 3);
    const World world = LifeView::Now();
    const Serial who = world ? serial_at(L, 1, world) : life::nobody;
    const Index i = world ? world.state->person(who) : none;
    if (i == none)
        return 0;
    Holding wish;
    wish.reason = text_at(L, 3);
    if (!is_name(wish.reason))
        return refused(L, "keep", "a reason is needed, the name he is given back by");
    const xr_string freedom = text_at(L, 2);
    const u8 row = life::names::find(freedoms, freedom);
    wish.duty = freedom == on_duty;
    if (!wish.duty && (row == none8 || life::Freedom(row) == life::Freedom::Free))
        return refused(L, "keep", "a class is household, tethered, fixed or on_duty");
    wish.who = who;
    wish.wanted = wish.duty ? life::Freedom::Free : life::Freedom(row);
    wish.module = module_of(wish.reason);
    wish.at = LifeView::Moment();
    wish.ours = wish.duty && !(world.state->people[i].marks & life::Marks::OnDuty);

    const auto same = std::ranges::find_if(s_book.held, [&](const Holding& held) {
        return held.who == who && held.duty == wish.duty && held.reason == wish.reason;
    });
    const bool duty = wish.duty, first = wish.ours;
    if (same == s_book.held.end())
        s_book.held.push_back(std::move(wish));
    else if (same->wanted == wish.wanted)
        return answered(L, true);
    else
        *same = std::move(wish);
    if (!duty)
        tell_class(world, who);
    else if (first)
        tell_duty(world, who, true);
    return answered(L, true);
}

// It is out of the book already.
void give_back(const World& world, const Holding& held)
{
    if (!held.duty)
        return tell_class(world, held.who);
    if (!held.ours)
        return;
    // The last of those who keep him with the player gives him back, whoever was the first.
    const auto another = std::ranges::find_if(s_book.held,
        [&held](const Holding& other) { return other.duty && other.who == held.who; });
    if (another == s_book.held.end())
        tell_duty(world, held.who, false);
    else
        another->ours = true;
}

int free_of(lua_State* const L)
{
    lua_settop(L, 2);
    const World world = LifeView::Now();
    const Serial who = world ? serial_at(L, 1, world) : life::nobody;
    if (who == life::nobody)
        return 0;
    const xr_string reason = text_at(L, 2);
    xr_vector<Holding> given;
    for (size_t i = 0; i < s_book.held.size();)
    {
        if (s_book.held[i].who != who || s_book.held[i].reason != reason)
        {
            ++i;
            continue;
        }
        given.push_back(std::move(s_book.held[i]));
        s_book.held.erase(s_book.held.begin() + i);
    }
    for (const Holding& held : given)
        give_back(world, held);
    return answered(L, !given.empty());
}

void tell_claim(const World& world, const xr_string& name)
{
    if (const Index i = world.map->place_named(name.c_str()); i != none)
        LifeFacts::Tell(life::fact::PlaceMark{.place = i, .flag = life::PlaceFlags::Claimed,
            .set = std::ranges::contains(s_book.claims, name, &Claim::place)});
}

// claim(place, reason) takes it, claim(place, reason, false) gives it back.
int claim(lua_State* const L)
{
    const bool set = lua_gettop(L) < 3 || lua_isnil(L, 3) || lua_toboolean(L, 3);
    lua_settop(L, 2);
    const World world = LifeView::Now();
    const Index i = world ? place_at(L, 1, world) : none;
    if (i == none)
        return 0;
    const xr_string& name = world.map->places[i].name;
    const xr_string reason = text_at(L, 2);
    if (!is_name(reason))
        return refused(L, "claim", "a reason is needed, the name the place is given back by");
    const auto mine = std::ranges::find_if(
        s_book.claims, [&](const Claim& by) { return by.place == name && by.reason == reason; });
    if ((mine != s_book.claims.end()) == set)
        return answered(L, set);
    if (set)
    {
        Claim& by = s_book.claims.emplace_back();
        by.module = module_of(reason);
        by.at = LifeView::Moment();
        by.reason = reason;
        by.place = name;
    }
    else
        s_book.claims.erase(mine);
    tell_claim(world, name);
    return answered(L, true);
}

// ---- what people would rather do ------------------------------------------------------------------------------------

// prefer(wish) asks for it, prefer(owner, false) withdraws all that the owner asked for.
int prefer(lua_State* const L)
{
    const bool withdraws = lua_gettop(L) >= 2 && !lua_isnil(L, 2) && !lua_toboolean(L, 2);
    lua_settop(L, 1);
    const World world = LifeView::Now();
    if (!world)
        return 0;
    if (withdraws)
        return answered(L, LifeWishes::Withdraw(s_book.wishes, text_at(L, 1)));

    LifeWishes::Wish wish;
    wish.owner = text_in(L, 1, "owner");
    if (!is_name(wish.owner))
        return refused(L, "prefer", "a wish needs an owner, the name it is withdrawn by");
    wish.module = module_of(wish.owner);
    push_field(L, 1, "who");
    const int who = lua_gettop(L);
    if (lua_type(L, who) == LUA_TSTRING)
    {
        wish.faction = text_at(L, who);
        if (world.rules->community_named(wish.faction.c_str()) == none8)
            return 0;
    }
    else if (!lua_isnil(L, who))
    {
        const Index company = company_at(L, who, world);
        if (company == none)
            return 0;
        wish.company = world.state->companies[company].key;
    }
    lua_settop(L, 1);
    if (has(L, 1, "outing"))
    {
        wish.outing = text_in(L, 1, "outing");
        if (row_at(world.rules->outings, wish.outing) == none8)
            return 0;
    }
    if (has(L, 1, "place"))
    {
        const Index place = place_in(L, 1, "place", world);
        if (place == none)
            return 0;
        wish.place = world.map->places[place].name;
    }
    constexpr double missing = std::numeric_limits<double>::infinity();
    push_field(L, 1, "weight");
    wish.weight = lua_type(L, -1) == LUA_TNUMBER ? lua_tonumber(L, -1) : missing;
    push_field(L, 1, "ends");
    wish.ends = lua_type(L, -1) == LUA_TNUMBER ? lua_tonumber(L, -1) : missing;
    const xr_string why = LifeWishes::Enter(s_book.wishes, std::move(wish), seconds_of(world, LifeView::Moment()));
    if (!why.empty())
        return refused(L, "prefer", why.c_str());
    return answered(L, true);
}

// ---- what a module adds ---------------------------------------------------------------------------------------------

int tell(lua_State* const L)
{
    lua_settop(L, 1);
    const World world = LifeView::Now();
    if (!world)
        return 0;
    const xr_string kind = text_in(L, 1, "kind");
    if (!is_name(kind))
        return refused(L, "tell", "`kind` is needed, the name the module has for what happened");
    if (life::names::find(life::names::entries, kind) != none8)
        return refused(L, "tell", "`kind` is a name of the life itself: what it says has happened to it");
    life::fact::Told told;
    told.text = text_in(L, 1, "text");
    if (told.text.size() > g_calls->told_text)
        return refused(L, "tell", std::format("`text` has {} characters at most", g_calls->told_text).c_str());
    if (has(L, 1, "place"))
    {
        told.place = place_in(L, 1, "place", world);
        if (told.place == none)
            return 0;
    }
    push_field(L, 1, "about");
    if (!lua_isnil(L, -1))
        told.who = serial_at(L, lua_gettop(L), world);
    lua_pop(L, 1);
    told.weight = u8(std::clamp(real_in(L, 1, "weight", g_calls->told_weight), 0., 100.));

    const u32 mark = crc32(kind.c_str(), u32(kind.size()));
    if (!std::ranges::contains(s_book.kinds, mark, &std::pair<u32, xr_string>::first))
        s_book.kinds.emplace_back(mark, kind);
    told.amount = s32(mark);
    LifeFacts::Tell(std::move(told));
    return answered(L, true);
}

int bring(lua_State* const L)
{
    lua_settop(L, 1);
    const World world = LifeView::Now();
    if (!world)
        return 0;
    life::fact::Bring coming;
    coming.squad = text_in(L, 1, "section");
    if (coming.squad.empty() || !pSettings->section_exist(coming.squad.c_str()))
        return refused(L, "bring", "there is no such section of a squad");
    const LifeEvidence::Brings who = LifeEvidence::SquadBrings(*world.rules, coming.squad.c_str());
    if ((who.community == none8) == (who.family == none8))
        return refused(L, "bring", "the section names neither a community nor a family of beasts the life knows");
    coming.community = who.community;
    coming.family = who.family;
    coming.source = place_in(L, 1, "source", world);
    coming.home = place_in(L, 1, "home", world);
    if ((has(L, 1, "source") && coming.source == none) || (has(L, 1, "home") && coming.home == none) ||
        (coming.source == none && coming.home == none))
        return 0;
    LifeFacts::Tell(std::move(coming));
    return answered(L, true);
}

// ---- the air --------------------------------------------------------------------------------------------------------

int air(lua_State* const L)
{
    lua_settop(L, 1);
    const World world = LifeView::Now();
    if (!world)
        return 0;
    const life::State& s = *world.state;
    const Time since = has(L, 1, "since") ? moment_of(world, real_in(L, 1, "since", 0.)) : 0;
    const u32 after = number_in(L, 1, "after"), asked = number_in(L, 1, "limit");
    const xr_string channel = text_in(L, 1, "channel");
    const int most = int(std::min(asked == no_number ? g_calls->said : asked, life::Limits::said));
    lua_newtable(L);
    int count = 0;
    for (auto said = s.said.rbegin(); said != s.said.rend() && count < most; ++said)
    {
        if (said->time < since || (after != no_number && said->number <= after))
            break;
        if (!channel.empty() && channel != row_name(world.rules->communities, said->channel))
            continue;
        push_said(L, world, *said);
        lua_rawseti(L, -2, ++count);
    }
    return 1;
}

constexpr luaL_Reg calls[]{
    {"person", &person},
    {"people", &people},
    {"group", &group},
    {"place", &place},
    {"faction", &faction},
    {"nest", &nest},
    {"incidents", &incidents},
    {"why", &why},
    {"now", &now},
    {"age", &age},
    {"clock", &clock_now},
    {"speed_owner", &speed_owner},
    {"set_speed", &set_speed},
    {"add_days", &add_days},
    {"set_ceiling", &set_ceiling},
    {"order", &order},
    {"release", &release},
    {"keep", &keep},
    {"free", &free_of},
    {"claim", &claim},
    {"prefer", &prefer},
    {"tell", &tell},
    {"bring", &bring},
    {"air", &air},
};

// ---- the book in a save: `xms_life` of the table alife_storage_manager keeps ----------------------------------------

constexpr pcstr saved_as = "xms_life";

template <class Row, class Fill>
void put_list(lua_State* const L, const pcstr key, const xr_vector<Row>& rows, const Fill& fill)
{
    if (rows.empty())
        return;
    lua_newtable(L);
    int count = 0;
    for (const Row& row : rows)
    {
        lua_newtable(L);
        fill(row);
        lua_rawseti(L, -2, ++count);
    }
    lua_setfield(L, -2, key);
}

// `take` finds the row at the index it is given.
template <class Take>
void each_in(lua_State* const L, const int at, const pcstr key, const Take& take)
{
    push_field(L, at, key);
    const int list = lua_gettop(L);
    if (lua_istable(L, list))
        for (int i = 1;; ++i)
        {
            lua_rawgeti(L, list, i);
            if (!lua_istable(L, -1))
                break;
            take(list + 1);
            lua_settop(L, list);
        }
    lua_settop(L, list - 1);
}

int save_book(lua_State* const L)
{
    if (!lua_istable(L, 1))
        return 0;
    lua_pushstring(L, saved_as);
    if (s_book.empty())
        lua_pushnil(L);
    else
    {
        lua_newtable(L);
        put_list(L, "orders", s_book.orders, [L](const Ordered& row) {
            put_text(L, "module", row.module.c_str());
            put_text(L, "owner", row.of.owner.c_str());
            put_text(L, "purpose", row.of.purpose.c_str());
            put_number(L, "key", row.key);
            put_number(L, "squad", row.squad);
            put_flag(L, "led", row.led);
        });
        put_list(L, "held", s_book.held, [L](const Holding& row) {
            put_text(L, "module", row.module.c_str());
            put_text(L, "reason", row.reason.c_str());
            put_number(L, "who", row.who);
            put_text(L, "class", row.duty ? on_duty : name_in(freedoms, size_t(row.wanted)));
            put_flag(L, "ours", row.ours);
        });
        put_list(L, "claims", s_book.claims, [L](const Claim& row) {
            put_text(L, "module", row.module.c_str());
            put_text(L, "reason", row.reason.c_str());
            put_text(L, "place", row.place.c_str());
        });
        put_list(L, "speeds", s_book.speeds, [L](const Pace& row) {
            put_text(L, "module", row.module.c_str());
            put_text(L, "owner", row.owner.c_str());
            put_number(L, "speed", row.speed);
        });
        put_list(L, "kinds", s_book.kinds,
            [L](const std::pair<u32, xr_string>& row) { put_text(L, "name", row.second.c_str()); });
        put_number(L, "speed_before", s_book.speed_before);
        put_list(L, "wishes", s_book.wishes, [L](const LifeWishes::Wish& row) {
            put_text(L, "module", row.module.c_str());
            put_text(L, "owner", row.owner.c_str());
            put_text(L, "faction", row.faction.c_str());
            put_number(L, "company", row.company);
            put_text(L, "outing", row.outing.c_str());
            put_text(L, "place", row.place.c_str());
            put_number(L, "weight", row.weight);
            put_number(L, "ends", row.ends);
        });
    }
    lua_rawset(L, 1);
    return 0;
}

int load_book(lua_State* const L)
{
    s_book = {};
    lua_settop(L, 1);
    push_field(L, 1, saved_as);
    each_in(L, 2, "orders", [L](const int at) {
        Ordered& row = s_book.orders.emplace_back();
        row.module = text_in(L, at, "module");
        row.of = {text_in(L, at, "owner"), text_in(L, at, "purpose")};
        row.key = number_in(L, at, "key");
        row.squad = u16(number_in(L, at, "squad"));
        row.led = truth_in(L, at, "led");
    });
    each_in(L, 2, "held", [L](const int at) {
        const xr_string freedom = text_in(L, at, "class");
        const u8 wanted = life::names::find(freedoms, freedom);
        if (freedom != on_duty && wanted == none8)
            return;
        Holding& row = s_book.held.emplace_back();
        row.module = text_in(L, at, "module");
        row.reason = text_in(L, at, "reason");
        row.who = number_in(L, at, "who");
        row.duty = freedom == on_duty;
        row.wanted = row.duty ? life::Freedom::Free : life::Freedom(wanted);
        row.ours = truth_in(L, at, "ours");
    });
    each_in(L, 2, "claims", [L](const int at) {
        Claim& row = s_book.claims.emplace_back();
        row.module = text_in(L, at, "module");
        row.reason = text_in(L, at, "reason");
        row.place = text_in(L, at, "place");
    });
    const double fastest = double(life::g_bounds->fastest);
    each_in(L, 2, "speeds", [L, fastest](const int at) {
        Pace& row = s_book.speeds.emplace_back();
        row.module = text_in(L, at, "module");
        row.owner = text_in(L, at, "owner");
        row.speed = s32(std::clamp(real_in(L, at, "speed", life::whole), 0., fastest));
    });
    each_in(L, 2, "kinds", [L](const int at) {
        const xr_string name = text_in(L, at, "name");
        s_book.kinds.emplace_back(crc32(name.c_str(), u32(name.size())), name);
    });
    s_book.speed_before = s32(std::clamp(real_in(L, 2, "speed_before", life::whole), 0., fastest));
    each_in(L, 2, "wishes", [L](const int at) {
        if (s_book.wishes.size() == LifeWishes::g_bounds->of_all)
            return;
        LifeWishes::Wish& row = s_book.wishes.emplace_back();
        row.module = text_in(L, at, "module");
        row.owner = text_in(L, at, "owner");
        row.faction = text_in(L, at, "faction");
        const u32 company = number_in(L, at, "company");
        row.company = company == no_number ? 0 : company;
        row.outing = text_in(L, at, "outing");
        row.place = text_in(L, at, "place");
        row.weight = std::clamp(real_in(L, at, "weight", 1.), LifeWishes::lightest(), LifeWishes::heaviest());
        row.ends = real_in(L, at, "ends", 0.);
    });
    return 0;
}

// ---- the book beside the state --------------------------------------------------------------------------------------

u32 s_next_mend = 0;

// What was told at a moment is in the published state when it is so much newer.
bool is_known(const World& world, const Said& said) { return world.state->now > said.at + life::minute; }

void mend_orders(const World& world)
{
    const life::State& s = *world.state;
    std::erase_if(s_book.orders, [&](const Ordered& given) {
        if (!is_known(world, given))
            return false;
        const Index i = s.company_keyed(given.key);
        if (i != none && is_gone(given))
            let_go(given);
        // One that is over is nobody's any more.
        return i == none || is_gone(given) ||
            (given.led ? !IsLedByScript(s.companies[i].object) : s.companies[i].urgency != life::Urgency::Order);
    });
}

void mend_held(const World& world)
{
    const life::State& s = *world.state;
    for (size_t i = 0; i < s_book.held.size();)
    {
        Holding& held = s_book.held[i];
        const Index who = s.person(held.who);
        if (who == none || is_gone(held))
        {
            const Holding was = std::move(held);
            s_book.held.erase(s_book.held.begin() + i);
            give_back(world, was);
            continue;
        }
        ++i;
        const life::Person& person_now = s.people[who];
        if (!is_known(world, held) || person_now.object == 0xffff)
            continue;
        // Somebody else gave back what this reason still asks for, or his body is a new one.
        if (held.duty && !(person_now.marks & life::Marks::OnDuty))
        {
            held.ours = true;
            held.at = LifeView::Moment();
            tell_duty(world, held.who, true);
        }
        else if (!held.duty && person_now.freedom < held.wanted)
        {
            held.at = LifeView::Moment();
            tell_class(world, held.who);
        }
    }
}

void mend_claims(const World& world)
{
    for (size_t i = 0; i < s_book.claims.size();)
    {
        Claim& by = s_book.claims[i];
        if (is_gone(by))
        {
            const xr_string name = by.place;
            s_book.claims.erase(s_book.claims.begin() + i);
            tell_claim(world, name);
            continue;
        }
        ++i;
        const Index at = world.map->place_named(by.place.c_str());
        if (at < world.state->places.size() && is_known(world, by) &&
            !(world.state->places[at].flags & life::PlaceFlags::Claimed))
        {
            by.at = LifeView::Moment();
            tell_claim(world, by.place);
        }
    }
}

void mend_speed(const World& world)
{
    xr_vector<Pace>& speeds = s_book.speeds;
    if (speeds.empty())
        return;
    std::erase_if(speeds, [](const Pace& pace) { return is_gone(pace); });
    if (speeds.empty())
        LifeFacts::Tell(life::fact::Speed{s_book.speed_before});
    else if (is_known(world, speeds.back()) && world.state->clock.speed != speeds.back().speed)
    {
        speeds.back().at = LifeView::Moment();
        LifeFacts::Tell(life::fact::Speed{speeds.back().speed});
    }
}

// (A squad that is no more leaves its key to nobody, so what was wished of it goes with it.)
void mend_wishes(const World& world)
{
    const double now = seconds_of(world, LifeView::Moment());
    std::erase_if(s_book.wishes, [&](const LifeWishes::Wish& wish) {
        return wish.ends <= now || is_gone(wish.module) ||
            (wish.company && world.state->company_keyed(wish.company) == none);
    });
}

// ---- the callbacks --------------------------------------------------------------------------------------------------

enum Callback : u8
{
    OnIncident,
    OnLeave,
    OnSaid,
    OnOwner,
    OnOuting,
    OnSeat,
    OnAge,
    OnLeap,
    CallbackCount
};

constexpr pcstr callbacks[]{"life_on_incident", "life_on_leave", "life_on_said", "life_on_owner", "life_on_outing",
    "life_on_seat", "life_on_age", "life_on_leap"};
static_assert(std::size(callbacks) == CallbackCount);

lua_State* s_lua = nullptr;       // that has the table xms.life
int s_listeners = LUA_NOREF;      // axr_main's table of names, by its reference in the registry
u32 s_faulty = 0;                 // a bit for each callback whose fault was said

struct Happened
{
    Callback what = OnOwner;
    u32 whom = 0; // a place, a company's key, a serial
    u8 before = none8, after = none8; // communities
};

// Of the state whose changes were told last, as much as is compared.
struct Seen
{
    std::weak_ptr<const life::State> state;
    std::weak_ptr<const life::Map> map;
    Time of = 0;             // State::now: a buffer nobody reads any more is published again
    u32 generation = 0;
    u32 listened = 0;        // a bit for each callback
    u32 entry = 0, said = 0; // the numbers that are next
    Time moment = 0;         // of the frame before
    Time leap_from = 0, leap_to = 0;
    s32 day = 0;             // of the age, whole
    s64 rebased = 0;         // Clock::T0
    xr_vector<u8> owners;

    struct OnWay
    {
        u32 key = 0;
        Index goal = none;
        u8 outing = none8; // none of whoever is not on the way out
    };
    xr_vector<OnWay> companies;

    struct Sits
    {
        Serial serial = life::nobody;
        u32 seat = ~0u;
        u8 activity = none8;
    };
    xr_vector<Sits> people;
    World looked;            // the state whose people are being compared; empty when that is done
    u32 looked_at = 0;
    bool looked_before = false; // `people` is of somebody: a difference is news

    xr_vector<Happened> happened;
    size_t told = 0;         // of them
};
Seen s_seen;

bool is_listened(lua_State* const L, const pcstr name)
{
    lua_rawgeti(L, LUA_REGISTRYINDEX, s_listeners);
    push_field(L, lua_gettop(L), name);
    bool any = false;
    if (lua_istable(L, -1))
    {
        lua_pushnil(L);
        any = lua_next(L, -2) != 0;
        if (any)
            lua_pop(L, 2);
    }
    lua_pop(L, 2);
    return any;
}

bool listens(const Callback to) { return s_seen.listened >> to & 1; }

// The way every callback of the game goes; `arguments` pushes them and says how many.
template <class Arguments>
void send(lua_State* const L, const Callback what, const Arguments& arguments)
{
    const int top = lua_gettop(L);
    lua_getglobal(L, "SendScriptCallback");
    if (lua_isfunction(L, -1))
    {
        lua_pushstring(L, callbacks[what]);
        const int count = arguments();
        if (lua_pcall(L, count + 1, 0, 0) && !(s_faulty >> what & 1))
        {
            s_faulty |= 1u << what;
            const pcstr error = lua_tostring(L, -1);
            Msg("! %s: %s", callbacks[what], error ? error : "failed without a word");
        }
    }
    lua_settop(L, top);
}

void push_name_or_nil(lua_State* const L, const World& world, const u8 community)
{
    if (community < world.rules->communities.size())
        lua_pushstring(L, world.rules->communities[community].name.c_str());
    else
        lua_pushnil(L);
}

// Nothing of what was before a game was loaded or begun is told as news.
void begin(const World& world)
{
    s_seen = {};
    s_seen.map = world.map;
    s_seen.generation = world.state->generation;
    s_seen.entry = world.state->next_entry;
    s_seen.said = world.state->air.next_said;
    s_seen.day = s32(std::floor(double(LifeView::Age()) / milliseconds_of_day));
    s_seen.rebased = world.state->clock.T0;

    // What was told just before the save is entered by the next step only.
    const auto told_now = [](auto& rows) {
        for (Said& row : rows)
            row.at = LifeView::Moment();
    };
    told_now(s_book.orders);
    told_now(s_book.held);
    told_now(s_book.claims);
    told_now(s_book.speeds);
}

void compare_owners(const World& world)
{
    const auto& places = world.state->places;
    const bool known = s_seen.owners.size() == places.size();
    s_seen.owners.resize(places.size(), none8);
    for (size_t i = 0; i < places.size(); ++i)
    {
        const u8 before = std::exchange(s_seen.owners[i], places[i].owner);
        if (known && before != places[i].owner && listens(OnOwner))
            s_seen.happened.push_back({OnOwner, u32(i), before, places[i].owner});
    }
}

// Who has set out: from home, or from one goal to the next.
void compare_companies(const World& world)
{
    if (!listens(OnOuting))
        return s_seen.companies.clear();
    const auto& companies = world.state->companies;
    const bool known = !s_seen.companies.empty();
    s_seen.companies.resize(companies.size());
    for (size_t i = 0; i < companies.size(); ++i)
    {
        const life::Company& company = companies[i];
        const bool out = company.key && company.way == life::Way::Walks && company.outing != none8 &&
            !(company.flags & life::Flags::Home);
        const Seen::OnWay on_way{company.key, out ? company.goal : none, out ? company.outing : none8};
        const Seen::OnWay before = std::exchange(s_seen.companies[i], on_way);
        const bool same = before.key == on_way.key && before.goal == on_way.goal && before.outing == on_way.outing;
        if (known && out && !same)
            s_seen.happened.push_back({.what = OnOuting, .whom = company.key});
    }
}

void compare_people()
{
    const World& world = s_seen.looked;
    const auto& now_here = world.state->people;
    const u32 end = std::min(u32(now_here.size()), s_seen.looked_at + g_news->people);
    s_seen.people.resize(now_here.size());
    for (; s_seen.looked_at < end; ++s_seen.looked_at)
    {
        const life::Person& who = now_here[s_seen.looked_at];
        const Seen::Sits sits{who.alive() ? who.serial : life::nobody, who.seat, who.activity};
        const Seen::Sits before = std::exchange(s_seen.people[s_seen.looked_at], sits);
        if (s_seen.looked_before && sits.serial != life::nobody && before.serial == sits.serial &&
            (before.seat != sits.seat || before.activity != sits.activity))
            s_seen.happened.push_back({.what = OnSeat, .whom = sits.serial});
    }
    if (end < now_here.size())
        return;
    s_seen.looked = {};
    s_seen.looked_before = true;
}

void look(lua_State* const L, const World& world)
{
    s_seen.state = world.state;
    s_seen.of = world.state->now;
    s_seen.listened = 0;
    for (u32 i = 0; s_listeners != LUA_NOREF && i < CallbackCount; ++i)
        s_seen.listened |= u32(is_listened(L, callbacks[i])) << i;
    compare_owners(world);
    compare_companies(world);
    if (!listens(OnSeat))
    {
        s_seen.people.clear();
        s_seen.looked = {};
        s_seen.looked_before = false;
    }
    else if (!s_seen.looked)
    {
        s_seen.looked = world;
        s_seen.looked_at = 0;
    }

    // A clock that was put on or slowed down says so itself (dead_air_x64_life_zone.age_shown).
    const s32 day = s32(std::floor(double(LifeView::Age()) / milliseconds_of_day));
    const bool rebased = std::exchange(s_seen.rebased, world.state->clock.T0) != world.state->clock.T0;
    if (std::exchange(s_seen.day, day) != day && !rebased && listens(OnAge))
        s_seen.happened.push_back({.what = OnAge, .whom = u32(std::max(day, 0))});
}

void tell_happened(lua_State* const L, const World& world, const Happened& what)
{
    const life::State& s = *world.state;
    if (what.what == OnOwner && what.whom < s.places.size())
        send(L, OnOwner, [&] {
            push_place(L, world, Index(what.whom));
            push_name_or_nil(L, world, what.after);
            push_name_or_nil(L, world, what.before);
            return 3;
        });
    else if (what.what == OnOuting)
    {
        if (const Index i = s.company_keyed(what.whom); i != none)
            send(L, OnOuting, [&] {
                push_group(L, world, i);
                return 1;
            });
    }
    else if (what.what == OnSeat)
    {
        const Index i = s.person(what.whom);
        if (i == none || s.people[i].object == 0xffff)
            return;
        const life::Person& who = s.people[i];
        send(L, OnSeat, [&] {
            lua_pushnumber(L, who.object);
            lua_newtable(L);
            put_number(L, "serial", who.serial);
            put_text(L, "activity", row_name(world.rules->activities, who.activity));
            put_time(L, world, "ends", who.until);
            if (who.seat < world.map->seats.size())
            {
                const life::Seat& seat = world.map->seats[who.seat];
                put_text(L, "kind", name_in(seats, size_t(seat.kind)));
                put_place(L, world, "place", seat.place);
                put_position(L, seat.x, seat.y, seat.z);
            }
            return 2;
        });
    }
    else if (what.what == OnAge)
        send(L, OnAge, [&] {
            lua_pushnumber(L, what.whom);
            lua_pushnumber(L, s.clock.speed / double(life::whole));
            return 2;
        });
}

template <class Spent>
bool tell_journal(lua_State* const L, const World& world, const Spent& spent)
{
    const life::State& s = *world.state;
    if (listens(OnIncident) || listens(OnLeave))
        for (auto entry = std::ranges::lower_bound(s.journal, s_seen.entry, {}, &life::Entry::number);
            entry != s.journal.end(); ++entry)
        {
            if (spent())
                return false;
            s_seen.entry = entry->number + 1;
            const auto incident = [&] {
                push_incident(L, world, *entry);
                return 1;
            };
            if (listens(OnIncident))
                send(L, OnIncident, incident);
            if (entry->kind == life::EntryKind::Left && listens(OnLeave))
                send(L, OnLeave, incident);
        }
    s_seen.entry = s.next_entry;
    return true;
}

template <class Spent>
void tell_said(lua_State* const L, const World& world, const Spent& spent)
{
    const life::State& s = *world.state;
    if (listens(OnSaid))
        for (auto said = std::ranges::lower_bound(s.said, s_seen.said, {}, &life::Said::number); said != s.said.end();
            ++said)
        {
            if (spent())
                return;
            s_seen.said = said->number + 1;
            send(L, OnSaid, [&] {
                push_said(L, world, *said);
                return 1;
            });
        }
    s_seen.said = s.air.next_said;
}

// The clock was put on: whoever counts by it hears so once the life has lived through that time and all of it is told.
void watch_the_clock()
{
    const Time moment = LifeView::Moment();
    if (moment == life::never)
        return;
    const Time before = std::exchange(s_seen.moment, moment);
    if (!before || moment <= before + g_news->leap * life::minute)
        return;
    if (!s_seen.leap_to)
        s_seen.leap_from = before;
    s_seen.leap_to = moment;
}

// ---- before the scripts of modules ----------------------------------------------------------------------------------

void enter_names(lua_State* const L)
{
    if (!CallbackNames::Push(L))
    {
        Msg("! [LIFE] axr_main has no table of callbacks that is known: life_on_... reach nobody");
        return;
    }
    const int names = lua_gettop(L);
    for (const pcstr name : callbacks)
        CallbackNames::Add(L, names, name);
    const auto listen = [&](const pcstr name, const lua_CFunction function) {
        push_field(L, names, name);
        if (lua_istable(L, -1))
        {
            lua_pushcfunction(L, function);
            lua_pushboolean(L, true);
            lua_rawset(L, -3);
        }
        lua_pop(L, 1);
    };
    listen("save_state", &save_book);
    listen("load_state", &load_book);
    lua_pushvalue(L, names);
    s_listeners = luaL_ref(L, LUA_REGISTRYINDEX);
}
} // namespace

void Enter(lua_State* const L)
{
    // The state of Lua before this one is gone, and its references with it.
    s_book = {};
    s_seen = {};
    s_listeners = LUA_NOREF;
    s_faulty = 0;
    s_lua = L;

    const int top = lua_gettop(L);
    lua_getglobal(L, "xms");
    if (!lua_istable(L, -1))
    {
        lua_newtable(L);
        lua_pushvalue(L, -1);
        lua_setglobal(L, "xms");
    }
    lua_newtable(L);
    for (const luaL_Reg& call : calls)
    {
        lua_pushcfunction(L, call.func);
        lua_setfield(L, -2, call.name);
    }
    lua_setfield(L, -2, "life");
    put_number(L, "life_api", 1);
    put_number(L, "life_numbers_api", 1);
    // The first state of Lua is made before the console and the settings of the player are there, and runs no game.
    if (g_pGamePersistent)
        enter_names(L);
    lua_settop(L, top);
}

void Tell()
{
    const World world = LifeView::Now();
    if (!world || !s_lua || !GEnv.ScriptEngine || GEnv.ScriptEngine->lua() != s_lua || !g_pGameLevel ||
        !g_pGameLevel->bReady)
        return;
    if (s_seen.map.lock() != world.map || s_seen.generation != world.state->generation)
        begin(world);
    if (Device.dwTimeGlobal >= s_next_mend || Device.dwTimeGlobal + 2 * g_news->mend_every < s_next_mend)
    {
        s_next_mend = Device.dwTimeGlobal + g_news->mend_every;
        mend_orders(world);
        mend_held(world);
        mend_claims(world);
        mend_speed(world);
        mend_wishes(world);
    }
    watch_the_clock();
    if (s_seen.state.lock() != world.state || s_seen.of != world.state->now)
        look(s_lua, world);
    if (s_seen.looked)
        compare_people();
    if (!s_seen.listened)
    {
        s_seen.entry = world.state->next_entry;
        s_seen.said = world.state->air.next_said;
        s_seen.leap_to = 0;
        s_seen.happened.clear();
        s_seen.told = 0;
        return;
    }

    CTimer timer;
    timer.Start();
    const auto spent = [&timer] { return timer.GetElapsed_us() > g_news->frame; };
    luaL_checkstack(s_lua, 40, "life");
    const bool all = tell_journal(s_lua, world, spent);
    tell_said(s_lua, world, spent);
    while (s_seen.told < s_seen.happened.size() && !spent())
    {
        const Happened what = s_seen.happened[s_seen.told++];
        tell_happened(s_lua, world, what);
    }
    if (s_seen.told == s_seen.happened.size())
    {
        s_seen.happened.clear();
        s_seen.told = 0;
    }
    if (all && s_seen.happened.empty() && s_seen.leap_to && world.state->now + life::minute >= s_seen.leap_to)
    {
        const u32 seconds = s_seen.leap_to - s_seen.leap_from;
        s_seen.leap_to = 0;
        if (listens(OnLeap))
            send(s_lua, OnLeap, [seconds] {
                lua_pushnumber(s_lua, seconds);
                return 1;
            });
    }
}

const xr_string& SpeedOwner()
{
    static const xr_string nobody_holds_it;
    return s_book.speeds.empty() ? nobody_holds_it : s_book.speeds.back().owner;
}

const OrderOf* Order(const u32 company) { return order_of(company); }

xr_vector<life::Wish> Wishes()
{
    const World world = LifeView::Now();
    const Time moment = LifeView::Moment();
    if (!world || s_book.wishes.empty() || moment == life::never)
        return {};
    return LifeWishes::Numbers(s_book.wishes, *world.rules, *world.map, seconds_of(world, moment), moment);
}

xr_string Kept(const Serial who)
{
    xr_string line;
    for (const Holding& held : s_book.held)
        if (held.who == who)
        {
            line += line.empty() ? "" : ", ";
            line += held.duty ? on_duty : name_in(freedoms, size_t(held.wanted));
            line += " by " + held.reason;
        }
    return line;
}

xr_string Claimed(const xr_string& terrain)
{
    xr_string line;
    for (const Claim& by : s_book.claims)
        if (by.place == terrain)
            line += (line.empty() ? "" : ", ") + by.reason;
    return line;
}
} // namespace LifeScript
