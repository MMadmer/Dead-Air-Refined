// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"
#include "run/life_zone.h"

#include "alife/alife_object_registry.h"
#include "alife/alife_simulator.h"
#include "alife/alife_time_manager.h"
#include "alife/life_facts.h"
#include "alife/life_view.h"
#include "alife/xrServer_Objects_ALife.h"
#include "base/ai_space.h"
#include "object/Level.h"
#include "player/Actor.h"
#include "run/life_carry.h"
#include "run/life_decisions.h"
#include "run/life_lua.h"

#include "xrCore/Tuning.h"
#include "xrLife/Amounts.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace LifeZone
{
namespace
{
// configs\engine\life_hazards.ltx
struct Hazards
{
    u32 look_every, settles_for, settles_frames;
    life::Time new_game, put_off_within, put_off_by, happened_within;

    void Read(const Tuning::Section& in)
    {
        in(look_every, "look_every");
        in(new_game, "new_game", 0, 10'000);
        new_game *= life::day;
        in(put_off_within, "put_off_within", 0, 10'000);
        put_off_within *= life::hour;
        in(put_off_by, "put_off_by", 0, 10'000);
        put_off_by *= life::hour;
        in(happened_within, "happened_within", 0, 10'000);
        happened_within *= life::hour;
        in(settles_for, "settles_for");
        in(settles_frames, "settles_frames");
    }
};
const Tuning::Table<Hazards> g_hazards{"engine_life_hazards"};

struct Driving
{
    u32 companies, answered_within;
    float away;
    life::Time driven_for;

    void Read(const Tuning::Section& in)
    {
        in(companies, "companies", 1);
        in(away, "away");
        in(driven_for, "driven_for", 0, 10'000);
        driven_for *= life::hour;
        in(answered_within, "answered_within");
    }
};
const Tuning::Table<Driving> g_driving{"engine_life_wave"};

// configs\engine\life_world.ltx: the bound the life itself holds the choice of the player to.
struct Choices
{
    s32 option_most;
    void Read(const Tuning::Section& in) { in(option_most, "option_most", 0); }
};
const Tuning::Table<Choices> g_choices{"engine_life_world"};

// ---- the names of the functions that state the age ------------------------------------------------------------------

struct AgeFunction
{
    xr_string script, name;
};

// Read once for the rules in force: they are read again whenever the settings are.
const xr_vector<AgeFunction>& age_functions(const LifeView::World& world)
{
    static xr_vector<AgeFunction> names;
    static std::weak_ptr<const life::Rules> read_for;
    if (read_for.lock() == world.rules)
        return names;

    read_for = world.rules;
    names.clear();
    if (!pSettings->line_exist("life_zone", "age_functions"))
        return names;
    const pcstr list = pSettings->r_string("life_zone", "age_functions");
    for (int i = 0, count = _GetItemCount(list); i < count; ++i)
    {
        string256 item;
        _GetItem(list, i, item);
        if (const pcstr dot = strchr(item, '.'); dot && dot != item && dot[1])
            names.push_back({ xr_string(item, size_t(dot - item)), xr_string(dot + 1) });
        else if (*item)
            Msg("! [LIFE] [life_zone] age_functions: [%s] is not <script>.<function>", item);
    }
    return names;
}

// Whether a function that stands under one of the names now is on the stack. A function that hands its work on by
// `return other(n)` has left it: `other` has to be named too.
bool asked_by_the_age(lua_State* const L, const LifeView::World& world)
{
    constexpr int frames = 4;
    for (const AgeFunction& function : age_functions(world))
    {
        // Looked at raw: a script that is not loaded yet runs nothing, and asking for it would load it.
        lua_pushlstring(L, function.script.data(), function.script.size());
        lua_rawget(L, LUA_GLOBALSINDEX);
        if (!lua_istable(L, -1))
        {
            lua_pop(L, 1);
            continue;
        }
        lua_pushlstring(L, function.name.data(), function.name.size());
        lua_rawget(L, -2);

        bool runs = false;
        lua_Debug frame;
        for (int i = 1; !runs && i <= frames && lua_isfunction(L, -1) && lua_getstack(L, i, &frame); ++i)
        {
            lua_getinfo(L, "f", &frame);
            runs = lua_rawequal(L, -1, -2) != 0;
            lua_pop(L, 1);
        }
        lua_pop(L, 2);
        if (runs)
            return true;
    }
    return false;
}

// ---- the hours of the hazards ---------------------------------------------------------------------------------------

struct Told // of one hazard
{
    bool raging = false;
    life::Time due = life::never;     // its hour; while it rages, when it began
    life::Time put_off = life::never; // the hour a leap passed over, when its manager was taken to put it off
};

struct Pack
{
    float distance = 0.f; // to the player
    u16 squad = 0xffff;
    Fvector at{};
};

struct Wave // the packs of one wave, gathered over some frames
{
    u32 intent = 0;
    size_t next = 0;
    xr_vector<Pack> found{};
};

struct Driven // a pack that runs from the hazard before the player's eyes
{
    u16 squad = 0xffff;
    life::Index goal = life::none;
    life::Time until = 0;
    u32 since = 0; // Device.dwTimeGlobal
};

xr_vector<Told> s_told;                   // by the index of the hazard
std::weak_ptr<const life::Map> s_told_to; // the life they were told to: every one has a ground of its own
u32 s_look_at = 0;                        // Device.dwTimeGlobal
u32 s_look_after = 0;                     // Device.dwFrame
Wave s_wave;
xr_vector<Driven> s_driven;

bool same_life(const LifeView::World& world) { return s_told_to.lock() == world.map; }

life::Time moved(const life::Time from, const double seconds)
{
    const double moment = std::clamp(double(from) + seconds, 0., double(life::never - 1));
    return life::Time(moment);
}

// The scripts' times come in floats of seconds, so the same hour is seldom the same number.
bool differ(const life::Time a, const life::Time b)
{
    if (a == life::never || b == life::never)
        return a != b;
    return (a > b ? a - b : b - a) > life::minute;
}

void tell(const u32 hazard, const life::HazardPhase phase, const life::Time when)
{
    LifeFacts::Tell(life::fact::Emission{ .hazard = u8(hazard), .phase = phase, .hour = when });
}

struct Hours // as the scripts have them, in seconds from now
{
    bool raging = false;
    std::optional<double> began; // ago
    std::optional<double> due;
    std::optional<double> ended; // the last one, ago
};

std::optional<double> number_at(lua_State* const L, const int index)
{
    if (lua_type(L, index) != LUA_TNUMBER)
        return {};
    const double number = lua_tonumber(L, index);
    return std::isfinite(number) ? std::optional(number) : std::nullopt;
}

// Nothing when the scripts know nothing of it yet, or never.
std::optional<Hours> ask(const pcstr hazard, const u32 place_in_line)
{
    constexpr int answers = 4;
    if (!LifeLua::Ask("dead_air_x64_life_zone.hours", answers, hazard, place_in_line))
        return {};
    lua_State* const L = GEnv.ScriptEngine->lua();
    std::optional<Hours> hours;
    if (lua_isboolean(L, -4))
        hours = Hours{ lua_toboolean(L, -4) != 0, number_at(L, -3), number_at(L, -2), number_at(L, -1) };
    lua_pop(L, answers);
    return hours;
}

void follow(const u32 hazard, const Hours& hours)
{
    using enum life::HazardPhase;
    Told& told = s_told[hazard];
    const life::Time now = LifeView::Moment();
    if (hours.raging)
    {
        const life::Time began = hours.began ? moved(now, -*hours.began) : told.raging ? told.due : now;
        if (!told.raging || differ(began, told.due))
            tell(hazard, Rages, began);
        told = { .raging = true, .due = began };
        return;
    }

    if (told.raging)
        tell(hazard, Over, now);
    else if (told.put_off != life::never && hours.ended)
    {
        // It was not put off after all: the manager lets it have happened behind the dark screen.
        const life::Time ended = moved(now, -*hours.ended);
        if (ended >= told.put_off && ended - told.put_off < g_hazards->happened_within)
        {
            tell(hazard, Rages, told.put_off);
            tell(hazard, Over, ended);
        }
    }
    const life::Time due = hours.due ? moved(now, *hours.due) : life::never;
    if (told.raging || differ(due, told.due))
        tell(hazard, Quiet, due);
    told = { .raging = false, .due = due };
}

void look(const LifeView::World& world)
{
    // The scripts know the emission as the first in line, the others by their order.
    u32 others = 0;
    const auto& hazards = world.rules->hazards;
    const u32 count = std::min(u32(hazards.size()), u32(s_told.size()));
    for (u32 i = 0; i < count; ++i)
        if (const auto hours = ask(hazards[i].name.c_str(), hazards[i].emission ? 0u : ++others))
            follow(i, *hours);
}

// False while the scripts are not ready to be asked.
bool begin(const LifeView::World& world)
{
    // The choice of the new game holds for the game it was made for alone.
    const life::Time now = LifeView::Moment();
    const bool young = now != life::never && now < g_hazards->new_game;
    const bool base_reward = LifeDecisions::IsBase("xr_effects.degradation_get_reward");
    if (!LifeLua::Truth("dead_air_x64_life_zone.begin", true, young, base_reward))
        return false;

    s_told_to = world.map;
    s_told.clear();
    for (const life::HazardState& hazard : world.state->hazards)
        s_told.push_back({ .raging = hazard.phase == life::HazardPhase::Rages, .due = hazard.hour });
    s_look_at = Device.dwTimeGlobal;
    s_look_after = 0;
    s_wave = {};
    s_driven.clear();
    return true;
}

// ---- the wave -------------------------------------------------------------------------------------------------------

// Nobody hunts on the way: a pack is calm until it is there, is hurt or has gone.
void keep_calm()
{
    std::erase_if(s_driven, [](const Driven& pack) {
        const life::Company* const company = LifeView::Squad(pack.squad);
        const bool goes = company && company->goal == pack.goal && company->way == life::Way::Walks;
        const bool calm = company && company->flags & life::Flags::Online && LifeView::Moment() < pack.until &&
            (goes || Device.dwTimeGlobal - pack.since < g_driving->answered_within);
        return !LifeLua::Truth("dead_air_x64_life_zone.calm", false, pack.squad, calm);
    });
}

// Another lair of the level, beyond the player as the pack sees him, so that the way there leads past him.
life::Index beyond(const life::Map& map, const life::Index level, const Fvector& from, const Fvector& player)
{
    const float away = g_driving->away;
    life::Index best = life::none;
    float nearest = flt_max;
    const life::Level& ground = map.levels[level];
    for (life::Index i = ground.first_place, end = life::Index(i + ground.places); i < end; ++i)
    {
        const life::Place& place = map.places[i];
        if (!(place.kinds & life::Kinds::Lair) || place.kinds & (life::Kinds::Base | life::Kinds::Neutral))
            continue;
        const Fvector there{ place.x, place.y, place.z };
        if (there.distance_to_sqr(player) < _sqr(away) || there.distance_to_sqr(from) < _sqr(away))
            continue;
        const Fvector way = Fvector().sub(there, from);
        const float along = clampr(Fvector().sub(player, from).dotproduct(way) / way.square_magnitude(), 0.f, 1.f);
        const float passes = Fvector().mad(from, way, along).distance_to_sqr(player);
        if (passes < nearest)
        {
            nearest = passes;
            best = i;
        }
    }
    return best;
}

// ---- what the scripts of the life ask -------------------------------------------------------------------------------

// Thousandths; below nought while there is no life.
double speed()
{
    const LifeView::World& world = LifeView::Now();
    return world ? double(world.state->clock.speed) : -1.;
}

bool set_speed(const double thousandths)
{
    if (!LifeView::Now() || !std::isfinite(thousandths) || thousandths < 0.)
        return false;
    LifeFacts::Tell(life::fact::Speed{ s32(std::min(thousandths, double(life::g_bounds->fastest))) });
    return true;
}

// Told when it differs from what the save has.
void set_population(const double people, const double beasts)
{
    const LifeView::World& world = LifeView::Now();
    if (!world || !std::isfinite(people) || !std::isfinite(beasts))
        return;
    const double most = g_choices->option_most;
    const life::fact::Options options{ s32(std::clamp(people, 0., most)), s32(std::clamp(beasts, 0., most)) };
    if (options.people != world.state->people_option || options.beasts != world.state->beasts_option)
        LifeFacts::Tell(options);
}

double interval() { return LifeView::Curve(life::Curves::Interval) / double(life::whole); }

bool spares_community(const pcstr name)
{
    const LifeView::World& world = LifeView::Now();
    if (!world || !name)
        return false;
    const auto& communities = world.rules->communities;
    const auto found = std::ranges::find(communities, std::string_view(name),
        [](const life::Community& community) { return std::string_view(community.name.c_str()); });
    return found != communities.end() && found->spared;
}

// A hazard does this one no harm: he is needed where he is, a script answers for him, or it spares his kind.
bool spares_person(const u16 object)
{
    const life::Person* const person = LifeView::Person(object);
    if (!person)
        return false;
    if (person->freedom >= life::Freedom::Tethered)
        return true;
    const LifeView::World& world = LifeView::Now();
    const auto& communities = world.rules->communities;
    if (person->community < communities.size() && communities[person->community].spared)
        return true;
    const auto& companies = world.state->companies;
    return person->company < companies.size() && (companies[person->company].flags & life::Flags::Protected) != 0;
}

void look_now() { s_look_at = Device.dwTimeGlobal; }
} // namespace

u64 StartSeen(lua_State* const L)
{
    const LifeView::World& world = LifeView::Now();
    const CALifeSimulator* const alife = world ? ai().get_alife() : nullptr;
    if (!alife)
        return Level().GetStartGameTime();
    if (!asked_by_the_age(L, world))
        return alife->time_manager().start_game_time();
    return alife->time_manager().game_time() - u64(LifeView::AgeAsked());
}

void Leaps(const u64 milliseconds)
{
    const LifeView::World& world = LifeView::Now();
    if (!world || !same_life(world))
        return;
    // Both managers put off an hour that lies shortly before the end of a sleep. One that is still ahead by then is told
    // a little later; one the leap passes over would have happened in between.
    const life::Time now = LifeView::Moment();
    const life::Time then = moved(now, double(milliseconds) / 1000.);
    for (u32 i = 0; i < s_told.size(); ++i)
    {
        Told& told = s_told[i];
        if (told.raging || told.due == life::never || told.due < now || told.due > then ||
            then - told.due >= g_hazards->put_off_within)
            continue;
        told = { .raging = false, .due = moved(then, double(g_hazards->put_off_by)), .put_off = told.due };
        tell(i, life::HazardPhase::Quiet, told.due);
    }
    // They settle their hours in the frames that follow.
    s_look_at = Device.dwTimeGlobal + g_hazards->settles_for;
    s_look_after = Device.dwFrame + g_hazards->settles_frames;
}
} // namespace LifeZone

namespace LifeTurns
{
void Zone(const LifeView::World& world, const Spent spent)
{
    if (!world || !Actor())
        return;
    if (!LifeZone::same_life(world) && !LifeZone::begin(world))
        return;
    if (spent() || Device.dwTimeGlobal < LifeZone::s_look_at || Device.dwFrame < LifeZone::s_look_after)
        return;
    LifeZone::s_look_at = Device.dwTimeGlobal + LifeZone::g_hazards->look_every;
    LifeZone::look(world);
    LifeZone::keep_calm();
}
} // namespace LifeTurns

namespace LifeCarry
{
Carried Carry(const Order& order, const life::intent::Wave& what)
{
    constexpr u16 told_by_others =
        life::Flags::Held | life::Flags::Protected | life::Flags::Resident | life::Flags::Player;
    const life::State& state = *order.world.state;
    const life::Map& map = *order.world.map;
    const CActor* const player = Actor();
    if (!player || !what.packs || what.level >= map.levels.size() || what.level != state.player.level)
        return Carried::Void;

    LifeZone::Wave& wave = LifeZone::s_wave;
    if (wave.intent != order.intent.number)
        wave = { .intent = order.intent.number };
    const size_t till = std::min(state.companies.size(), wave.next + LifeZone::g_driving->companies);
    for (; wave.next < till; ++wave.next)
    {
        const life::Company& pack = state.companies[wave.next];
        if (!pack.key || pack.family == life::none8 || (pack.flags & told_by_others))
            continue;
        if (!(pack.flags & life::Flags::Online))
            continue;
        if (pack.vertex == life::none || map.vertices[pack.vertex].level != what.level)
            continue;
        if (const CSE_ALifeDynamicObject* const squad = ai().alife().objects().object(pack.object, true))
        {
            const Fvector at = squad->Position();
            wave.found.push_back({ at.distance_to(player->Position()), pack.object, at });
        }
    }
    if (wave.next < state.companies.size())
        return Carried::Later;

    std::ranges::sort(wave.found, {}, [](const LifeZone::Pack& pack) { return std::pair(pack.distance, pack.squad); });
    u32 driven = 0;
    const life::Time until = LifeView::Moment() + LifeZone::g_driving->driven_for;
    for (const LifeZone::Pack& pack : wave.found)
    {
        if (driven == what.packs)
            break;
        const life::Index goal = LifeZone::beyond(map, what.level, pack.at, player->Position());
        if (goal == life::none)
            continue;
        LifeFacts::Tell(life::fact::Order{ .squad = pack.squad, .place = goal, .until = until });
        LifeZone::s_driven.push_back({ pack.squad, goal, until, Device.dwTimeGlobal });
        ++driven;
    }
    wave = {};
    return Carried::Done;
}

Carried Carry(const Order& order, const life::intent::AgeShown&)
{
    const double days = double(LifeView::Age()) / (1000. * life::day);
    LifeLua::Do("dead_air_x64_life_zone.age_shown", days, order.world.state->clock.speed);
    return Carried::Done;
}
} // namespace LifeCarry

struct LifeZoneExport
{
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

void LifeZoneExport::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState, "life_engine")
    [
        def("zone_speed", &LifeZone::speed),
        def("zone_set_speed", &LifeZone::set_speed),
        def("zone_set_population", &LifeZone::set_population),
        def("zone_interval", &LifeZone::interval),
        def("zone_spares_community", &LifeZone::spares_community),
        def("zone_spares_person", &LifeZone::spares_person),
        def("zone_look_now", &LifeZone::look_now)
    ];
}
