// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Births, owners of places and relations of the life (LIFE.md, 11, 3 and 4). What a terrain admits is asked of
// its own lines, one terrain a frame. Who is born is made by the function that stands in the class of the terrains,
// whoever wrote it, and is where he comes from before anything has seen him. The Lua half is
// dead_air_x64_life_births.script.

#include "pch_script.h"

#include "alife/alife_graph_registry.h"
#include "alife/alife_level_registry.h"
#include "alife/alife_object_registry.h"
#include "alife/alife_schedule_registry.h"
#include "alife/alife_simulator.h"
#include "alife/life_evidence.h"
#include "alife/life_facts.h"
#include "alife/life_view.h"
#include "alife/xms_world.h"
#include "alife/xrServer_Objects_ALife.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "base/ai_space.h"
#include "base/factions.h"
#include "object/relation_registry.h"
#include "player/Actor.h"
#include "run/life_carry.h"
#include "run/life_decisions.h"
#include "run/life_lua.h"

#include <algorithm>
#include <memory>
#include <utility>

namespace LifeBirths
{
namespace
{
using LifeCarry::Carried;
using LifeCarry::Order;

constexpr u32 stretch = 32;   // rows of a table looked through in a frame
constexpr u32 most_asked = 8; // terrains asked for one birth before it is given up
constexpr u32 not_asked = ~0u;

// What is known of a place beside the state of the life.
struct Known
{
    life::Time due = 0;       // when its lines are asked again
    life::Time uncounted = 0; // when it is asked for what no account knows; 0 not yet set
    life::Time told = 0;      // when a script's word on its owner was last passed on
    u32 round = not_asked;    // Turn::round of its answers
    u8 owner = life::none8;   // as the scripts had it when it was last seen or written
    bool seen = false;
};

// A birth some terrain refused: the others with a line for the same kind are looked through for the nearest.
struct Refused
{
    u32 intent = 0;
    xr_vector<life::Index> by;
    u32 looked = 0;
    life::Index nearest = life::none;
    u32 metres = ~0u;
};

struct Turn
{
    std::weak_ptr<const life::Map> map; // of the world all this is about
    xr_vector<Known> places;
    xr_vector<s16> relations; // [a * communities + b], as the game had them when they were last seen or written
    xr_vector<Refused> refused;
    life::Time moment = 0;    // of the last frame
    u32 round = 0;            // another one makes every answer old
    u32 world_rules = 0;      // XmsWorld::Revision of the answers
    u32 next_asked = 0, next_seen = 0, next_related = 0;
    u32 born_in = ~0u;        // the frame of the last birth
};
Turn s_turn;

// The rules a section is judged by while the scripts are asked; null at any other time.
const life::Rules* s_asking = nullptr;

class Asking
{
    const life::Rules* m_before;

public:
    explicit Asking(const life::Rules& rules) : m_before(std::exchange(s_asking, &rules)) {}
    ~Asking() { s_asking = m_before; }
    Asking(const Asking&) = delete;
    Asking& operator=(const Asking&) = delete;
};

// Whoever is registered while it stands answers the intent, and is told of when it ends.
class Answering
{
public:
    explicit Answering(const u32 intent) { LifeFacts::Answering(intent); }
    ~Answering() { LifeFacts::Answering(0); }
    Answering(const Answering&) = delete;
    Answering& operator=(const Answering&) = delete;
};

s16 relation_in_game(const u32 from, const u32 to)
{
    return s16(std::clamp(RELATION_REGISTRY::GetCommunityRelation(int(from), int(to)), -32768, 32767));
}

// What is remembered belongs to one world; another begins with nothing.
void enter(const LifeView::World& world)
{
    if (s_turn.map.lock() == world.map)
        return;
    s_turn = Turn{};
    s_turn.map = world.map;
    s_turn.places.resize(world.map->places.size());

    const u32 count = u32(world.rules->communities.size());
    s_turn.relations.resize(size_t(count) * count);
    const life::State* const state =
        world.state && world.state->relations.size() == s_turn.relations.size() ? world.state.get() : nullptr;
    for (u32 from = 0; from < count; ++from)
    {
        for (u32 to = 0; to < count; ++to)
        {
            const size_t at = size_t(from) * count + to;
            s_turn.relations[at] = state ? state->relations[at].value : relation_in_game(from, to);
            // The game reads them out of its data at every start: what a saved life has made of them is put back.
            if (state && state->now && s_turn.relations[at] != relation_in_game(from, to))
                RELATION_REGISTRY::SetCommunityRelation(int(from), int(to), s_turn.relations[at]);
        }
    }
}

bool on_players_level(const life::Map& map, const life::Index level, const CALifeSimulator& alife)
{
    return level < map.levels.size() && map.levels[level].id == alife.graph().level().level_id();
}

// ---- lines ----------------------------------------------------------------------------------------------------------

// What a place admits now. Whether it is open is asked with the age of the Zone, its lines with that of its region.
life::fact::Lines ask(const LifeView::World& world, const life::Index place, const life::Time now)
{
    const life::Place& terrain = world.map->places[place];
    const size_t columns = world.rules->communities.size() + world.rules->families.size();
    life::fact::Lines lines;
    lines.place = place;
    lines.admitted.assign(columns, 0);

    const Asking asking(*world.rules);
    lines.open = LifeLua::Truth("dead_air_x64_life_births.is_open", true, terrain.object);
    const LifeView::AgeOfRegion age(terrain.region);
    if (LifeLua::Ask("dead_air_x64_life_births.lines", 1, terrain.object))
    {
        lua_State* const L = GEnv.ScriptEngine->lua();
        for (size_t column = 0; lua_istable(L, -1) && column < columns; ++column)
        {
            lua_rawgeti(L, -1, int(column));
            lines.admitted[column] = u8(std::clamp<int>(int(lua_tointeger(L, -1)), 0, 255));
            lua_pop(L, 1);
        }
        lua_pop(L, 1);
    }

    Known& known = s_turn.places[place];
    known.due = now + life::day;
    known.round = s_turn.round;
    return lines;
}

// Every answer is old now; the player's level is asked first.
void renew(const LifeView::World& world)
{
    ++s_turn.round;
    const CALifeSimulator& alife = ai().alife();
    const u32 count = u32(s_turn.places.size());
    for (u32 level = 0; level < world.map->levels.size(); ++level)
        if (on_players_level(*world.map, life::Index(level), alife))
            s_turn.next_asked = (world.map->levels[level].first_place + count - 1) % count;
}

life::Index next_due(const life::Time now)
{
    const u32 count = u32(s_turn.places.size());
    for (u32 looked = std::min(count, stretch); looked; --looked)
    {
        s_turn.next_asked = (s_turn.next_asked + 1) % count;
        const Known& known = s_turn.places[s_turn.next_asked];
        if (known.round != s_turn.round || now >= known.due)
            return life::Index(s_turn.next_asked);
    }
    return life::none;
}

// ---- owners ---------------------------------------------------------------------------------------------------------

u8 community_on_top(const life::Rules& rules, lua_State* const L)
{
    return lua_type(L, -1) == LUA_TSTRING ? LifeEvidence::Community(rules, lua_tostring(L, -1)) : life::none8;
}

u8 owner_of(const LifeView::World& world, const life::Index place)
{
    if (!LifeLua::Ask("dead_air_x64_life_births.owner", 1, world.map->places[place].object))
        return life::none8;
    lua_State* const L = GEnv.ScriptEngine->lua();
    const u8 owner = community_on_top(*world.rules, L);
    lua_pop(L, 1);
    return owner;
}

// A script gave the place to somebody: the life takes it as it is, and the lines of the place are asked anew.
void take_owner(const life::Index place, const u8 owner, const life::Time now)
{
    Known& known = s_turn.places[place];
    known.round = not_asked;
    known.told = now;
    known.owner = owner;
    known.seen = true;
    LifeFacts::Tell(life::fact::Owner{place, owner});
}

void give_owner(const LifeView::World& world, const life::Index place, const u8 owner)
{
    const bool somebody = owner < world.rules->communities.size();
    LifeLua::Do("dead_air_x64_life_births.own", world.map->places[place].object,
        somebody ? world.rules->communities[owner].name.c_str() : pcstr(nullptr));
    Known& known = s_turn.places[place];
    known.round = not_asked;
    known.owner = somebody ? owner : life::none8;
    known.seen = true;
}

// One terrain a frame: whether it takes part in the pass over the offline world, and whose it is.
void look_at_next(const LifeView::World& world, const life::Time now)
{
    s_turn.next_seen = (s_turn.next_seen + 1) % u32(s_turn.places.size());
    const life::Index place = life::Index(s_turn.next_seen);
    const life::Place& row = world.map->places[place];
    CSE_ALifeDynamicObject* const terrain = ai().alife().objects().object(row.object, true);
    if (!terrain)
        return;

    // Far away it has nothing to do of its own: its lines, its owner and who stays there are asked and written here.
    CALifeSimulator& alife = terrain->alife();
    const bool rests = !on_players_level(*world.map, row.level, alife) &&
        !LifeDecisions::HeldByScript(LifeDecisions::Decision::PlaceTurn);
    if (rests)
        alife.scheduled().remove(terrain, true);
    else if (!terrain->m_bOnline)
        alife.scheduled().add(terrain);

    const bool script_owns = LifeDecisions::HeldByScript(LifeDecisions::Decision::PlaceOwner);
    if (!LifeLua::Ask("dead_air_x64_life_births.visit", 1, row.object, rests))
        return;
    lua_State* const L = GEnv.ScriptEngine->lua();
    const u8 owner = community_on_top(*world.rules, L);
    lua_pop(L, 1);

    Known& known = s_turn.places[place];
    if (!known.seen)
    {
        known.owner = owner;
        known.seen = true;
    }
    const u8 published = world.state->places[place].owner;
    const bool differs = published != owner && world.state->now > known.told;
    if (owner != known.owner || (differs && script_owns))
        take_owner(place, owner, now);
    else if (differs)
        give_owner(world, place, published);
}

// ---- relations ------------------------------------------------------------------------------------------------------

// What scripts have made of them since, a row a frame.
void compare_relations(const LifeView::World& world)
{
    const u32 count = u32(world.rules->communities.size());
    if (!count || world.state->relations.size() != s_turn.relations.size())
        return;
    const u32 from = s_turn.next_related = (s_turn.next_related + 1) % count;
    for (u32 to = 0; to < count; ++to)
    {
        const size_t at = size_t(from) * count + to;
        const s16 value = relation_in_game(from, to);
        if (value == s_turn.relations[at])
            continue;
        s_turn.relations[at] = value;
        LifeFacts::Tell(life::fact::Relations{u8(from), u8(to), value});
    }
}

// ---- births ---------------------------------------------------------------------------------------------------------

// Within the border of what is online whoever appears is seen appearing.
bool in_sight(const life::Map& map, const life::Index place)
{
    if (place >= map.places.size())
        return false;
    const life::Place& at = map.places[place];
    const CALifeSimulator& alife = ai().alife();
    const Fvector where = Fvector().set(at.x, at.y, at.z);
    return on_players_level(map, at.level, alife) &&
        where.distance_to(alife.graph().actor()->o_Position) <= alife.online_distance();
}

// To the point of the game graph a place lies at.
void put(const u16 object, const life::Map& map, const life::Index place)
{
    const auto* const squad =
        smart_cast<const CSE_ALifeOnlineOfflineGroup*>(ai().alife().objects().object(object, true));
    const life::Index vertex = place < map.places.size() ? map.places[place].vertex : life::none;
    if (!squad || !squad->npc_count() || vertex >= map.vertices.size())
        return;
    const life::Vertex& at = map.vertices[vertex];
    squad->alife().teleport_object(object, GameGraph::_GRAPH_ID(vertex), at.node, Fvector().set(at.x, at.y, at.z));
    LifeLua::Do("dead_air_x64_life_births.moved", object);
}

// Calls the function of the terrain for a kind, or makes the very squad of a section; whether somebody came.
bool bear(const LifeView::World& world, const life::intent::Bear& what, const u32 intent, const life::Index place,
    const u32 column)
{
    const life::Place& terrain = world.map->places[place];
    const Answering answering(intent);
    {
        const Asking asking(*world.rules);
        const LifeView::AgeOfRegion age(terrain.region);
        if (what.section)
            LifeLua::Do("dead_air_x64_life_births.create", terrain.object, world.state->name(what.section));
        else
            LifeLua::Do("dead_air_x64_life_births.bear", terrain.object, column);
    }
    const xr_vector<u16> squads = LifeFacts::Answers();
    if (what.from != place)
        for (const u16 squad : squads)
            put(squad, *world.map, what.from);
    return !LifeFacts::Answers().empty(); // a script may have let it go again
}

// Whether the table was looked through to its end; then `refused.nearest` is the one to ask, or none.
bool find_another(const LifeView::World& world, const life::intent::Bear& what, const u32 column, Refused& refused)
{
    const xr_vector<life::Place>& places = world.map->places;
    const u32 count = u32(places.size()), end = std::min(refused.looked + stretch, count);
    for (; refused.looked < end; ++refused.looked)
    {
        const life::Index place = life::Index(refused.looked);
        // Beasts are of the account of a region.
        if (!world.state->line(*world.rules, place, column) ||
            (world.state->places[place].flags & life::PlaceFlags::Closed) ||
            (what.community == life::none8 && places[place].region != places[what.place].region) ||
            std::ranges::find(refused.by, place) != refused.by.end())
            continue;
        if (const u32 metres = world.map->metres(what.place, place); metres < refused.metres)
        {
            refused.metres = metres;
            refused.nearest = place;
        }
    }
    return refused.looked >= count;
}

// ---- asked by the script --------------------------------------------------------------------------------------------

// In which column of the lines a section of a squad stands: a community, or a family after all of them; -1 in none.
int admits(const pcstr section)
{
    if (!s_asking || !section || !pSettings->section_exist(section))
        return -1;
    const LifeEvidence::Brings brings = LifeEvidence::SquadBrings(*s_asking, section);
    if (brings.community != life::none8)
        return brings.community;
    return brings.family == life::none8 ? -1 : int(s_asking->communities.size()) + brings.family;
}

// The communities the squads of the data belong to, a comma after each.
pcstr peoples()
{
    static xr_string names;
    names.clear();
    const RelationTable& communities = factions().communities;
    xr_vector<u8> met(size_t(communities.size()), 0);
    for (CInifile::Sect* const section : pSettings->sections())
    {
        pcstr faction = nullptr;
        if (!section->line_exist("faction", &faction) || !faction ||
            !(section->line_exist("npc") || section->line_exist("npc_random")))
            continue;
        const int community = communities.find(faction);
        if (community == RelationTable::none || std::exchange(met[size_t(community)], u8(1)))
            continue;
        names += faction;
        names += ',';
    }
    return names.c_str();
}

// ---- intents --------------------------------------------------------------------------------------------------------

Carried carry(const Order& order, const life::intent::Bear& what)
{
    const LifeView::World& world = order.world;
    const u32 communities = u32(world.rules->communities.size());
    const bool people = what.community < communities;
    const bool somebody = what.section ? pSettings->section_exist(world.state->name(what.section)) :
                                         people || what.family < world.rules->families.size();
    if (!somebody || what.place >= world.map->places.size())
        return Carried::Void;

    enter(world);
    // It makes a whole company: one a frame. A terrain refuses near the player, but is not asked for one very squad.
    const bool at_the_place = what.section && what.from >= world.map->places.size();
    if (s_turn.born_in == Device.dwFrame || in_sight(*world.map, at_the_place ? what.place : what.from))
        return Carried::Later;

    const u32 column = people ? what.community : communities + what.family;
    const u32 intent = order.intent.number;
    auto refused = std::ranges::find(s_turn.refused, intent, &Refused::intent);
    life::Index place = what.place;
    if (refused != s_turn.refused.end())
    {
        if (!find_another(world, what, column, *refused))
            return Carried::Later;
        place = refused->nearest;
        if (place == life::none)
        {
            s_turn.refused.erase(refused);
            return Carried::Void;
        }
    }

    s_turn.born_in = Device.dwFrame;
    if (bear(world, what, intent, place, column))
    {
        if (refused != s_turn.refused.end())
            s_turn.refused.erase(refused);
        return Carried::Done;
    }

    // Near the player, or full, or its function has nobody for it.
    if (what.section)
        return Carried::Void;
    if (refused == s_turn.refused.end())
    {
        // Those told void meanwhile are never asked for again.
        if (s_turn.refused.size() >= stretch)
            s_turn.refused.erase(s_turn.refused.begin());
        refused = s_turn.refused.insert(s_turn.refused.end(), Refused{});
        refused->intent = intent;
    }
    refused->by.push_back(place);
    refused->looked = 0;
    refused->nearest = life::none;
    refused->metres = ~0u;
    if (refused->by.size() < most_asked)
        return Carried::Later;
    s_turn.refused.erase(refused);
    return Carried::Void;
}

Carried carry(const Order& order, const life::intent::AskLines& what)
{
    if (what.place >= order.world.map->places.size())
        return Carried::Void;
    enter(order.world);
    LifeFacts::Tell(ask(order.world, what.place, LifeView::Moment()));
    return Carried::Done;
}

Carried carry(const Order& order, const life::intent::Own& what)
{
    const LifeView::World& world = order.world;
    if (what.place >= world.map->places.size())
        return Carried::Void;
    enter(world);

    const Known& known = s_turn.places[what.place];
    const u8 owner = owner_of(world, what.place);
    // Whatever a script wrote goes before what was decided without knowing of it.
    if ((known.seen && owner != known.owner) || LifeDecisions::HeldByScript(LifeDecisions::Decision::PlaceOwner))
    {
        take_owner(what.place, owner, LifeView::Moment());
        return Carried::Void;
    }
    if (known.told > order.intent.time)
        return Carried::Void;
    give_owner(world, what.place, what.community);
    return Carried::Done;
}

Carried carry(const Order& order, const life::intent::Relate& what)
{
    const xr_vector<life::Community>& communities = order.world.rules->communities;
    if (what.a >= communities.size() || what.b >= communities.size())
        return Carried::Void;
    enter(order.world);
    LifeLua::Do("dead_air_x64_life_births.relate", communities[what.a].name.c_str(), communities[what.b].name.c_str(),
        what.value);
    s_turn.relations[size_t(what.a) * communities.size() + what.b] = relation_in_game(what.a, what.b);
    return Carried::Done;
}

// ---- the frame ------------------------------------------------------------------------------------------------------

void turn(const LifeView::World& world, const LifeTurns::Spent spent)
{
    enter(world);
    const life::Time now = LifeView::Moment();
    if (now == life::never || s_turn.places.empty())
        return;
    if (now > s_turn.moment + life::hour || s_turn.world_rules != XmsWorld::Revision())
        renew(world);
    s_turn.moment = now;
    s_turn.world_rules = XmsWorld::Revision();

    look_at_next(world, now);
    compare_relations(world);
    if (spent())
        return;

    // A flag of a story one of them names has changed; or its day is over.
    const double terrain = LifeLua::Number("dead_air_x64_life_births.with_changed_flag", -1.);
    life::Index place = terrain >= 0. ? world.map->place_of(u16(terrain)) : life::none;
    if (place == life::none)
        place = next_due(now);
    if (place == life::none)
        return;
    LifeFacts::Tell(ask(world, place, now));

    Known& known = s_turn.places[place];
    if (now < known.uncounted || s_turn.born_in == Device.dwFrame)
        return;
    if (known.uncounted)
        LifeLua::Do("dead_air_x64_life_births.bear_uncounted", world.map->places[place].object);
    known.uncounted = now + life::day;
}

void census(const LifeView::World& world, const life::Time now, xr_vector<life::Fact>& facts)
{
    enter(world);
    const u32 count = u32(world.map->places.size());
    for (u32 i = 0; i < count; ++i)
    {
        const life::Index place = life::Index(i);
        life::fact::Lines lines = ask(world, place, now);
        Known& known = s_turn.places[place];
        known.due = now + 1 + life::Time(u64(life::day) * i / count); // from now on one after another over the day
        known.owner = owner_of(world, place);
        known.seen = true;
        const u8 before = world.state && i < world.state->places.size() ? world.state->places[i].owner : life::none8;
        if (known.owner != before)
            facts.push_back({now, life::fact::Owner{place, known.owner}});
        facts.push_back({now, std::move(lines)});
    }

    const u32 communities = u32(world.rules->communities.size());
    for (u32 pair = 0; !world.state && pair < communities * communities; ++pair)
    {
        const u8 from = u8(pair / communities), to = u8(pair % communities);
        if (s_turn.relations[pair] != world.rules->pair(from, to).relation)
            facts.push_back({now, life::fact::Relations{from, to, s_turn.relations[pair]}});
    }
    s_turn.moment = now;
    s_turn.world_rules = XmsWorld::Revision();
    // Without the player in the game some conditions cannot answer: all are asked again once he is there.
    if (!g_actor)
        ++s_turn.round;
}
} // namespace
} // namespace LifeBirths

namespace LifeCarry
{
Carried Carry(const Order& order, const life::intent::Bear& what) { return LifeBirths::carry(order, what); }
Carried Carry(const Order& order, const life::intent::AskLines& what) { return LifeBirths::carry(order, what); }
Carried Carry(const Order& order, const life::intent::Own& what) { return LifeBirths::carry(order, what); }
Carried Carry(const Order& order, const life::intent::Relate& what) { return LifeBirths::carry(order, what); }
} // namespace LifeCarry

namespace LifeTurns
{
void Births(const LifeView::World& world, const Spent spent) { LifeBirths::turn(world, spent); }

void CensusOfPlaces(const LifeView::World& world, const life::Time now, xr_vector<life::Fact>& facts)
{
    LifeBirths::census(world, now, facts);
}
} // namespace LifeTurns

struct LifeBirthsExport
{
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

void LifeBirthsExport::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState, "life_engine")
    [
        def("births_admits", &LifeBirths::admits),
        def("births_peoples", &LifeBirths::peoples)
    ];
}
