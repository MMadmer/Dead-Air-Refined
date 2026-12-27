// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "pch_script.h"
#include "run/far_life_game.h"

#include "alife/alife_simulator.h"
#include "alife/alife_smart_terrain_task.h"
#include "alife/far_reader.h"
#include "base/ai_space.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "item/Inventory.h"
#include "item/Torch.h"
#include "object/Level.h"
#include "place/ZoneCampfire.h"

#include "xrAICore/Navigation/game_graph.h"
#include "xrAICore/Navigation/level_graph.h"
#include "xrEngine/EffectStage.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/env/EnvironmentFrame.h"
#include "xrScriptEngine/script_engine.hpp"

namespace
{
using namespace crowd::far_life;

// Goes from table to table of the scripts and reads their fields as they lie there: nothing of the scripts is called, made
// or changed.
class ScriptTables
{
    lua_State* const m_state;
    const int m_top;

    // An object of a class of the scripts gives way to the table of its fields.
    bool is_table() const
    {
        if (lua_isuserdata(m_state, -1) && luabind::detail::get_instance(m_state, -1))
        {
            lua_getfenv(m_state, -1);
            lua_remove(m_state, -2);
        }
        return lua_istable(m_state, -1);
    }

    void field(const pcstr name) const
    {
        lua_pushstring(m_state, name);
        lua_rawget(m_state, -2);
    }

public:
    explicit ScriptTables(lua_State* const state) : m_state(state), m_top(lua_gettop(state)) {}
    ~ScriptTables() { lua_settop(m_state, m_top); }
    ScriptTables(const ScriptTables&) = delete;
    ScriptTables& operator=(const ScriptTables&) = delete;

    // To a global table, from wherever it was.
    bool open(const pcstr name) const
    {
        lua_settop(m_state, m_top);
        lua_pushstring(m_state, name);
        lua_rawget(m_state, LUA_GLOBALSINDEX);
        return is_table();
    }
    // To a table in the one it is at.
    bool go(const pcstr name) const
    {
        field(name);
        return is_table();
    }
    bool go(const u16 number) const
    {
        lua_rawgeti(m_state, -1, number);
        return is_table();
    }

    bool truth(const pcstr name) const
    {
        field(name);
        const bool value = lua_toboolean(m_state, -1) != 0;
        lua_pop(m_state, 1);
        return value;
    }
    // As long as the table has it.
    pcstr text(const pcstr name) const
    {
        field(name);
        const pcstr value = lua_type(m_state, -1) == LUA_TSTRING ? lua_tostring(m_state, -1) : "";
        lua_pop(m_state, 1);
        return value;
    }
    u32 node(const pcstr name) const
    {
        field(name);
        return take_node();
    }
    u32 node(const u16 number) const
    {
        lua_rawgeti(m_state, -1, number);
        return take_node();
    }
    template <typename T>
    const T* object(const pcstr name) const
    {
        field(name);
        const auto* const instance = lua_isuserdata(m_state, -1) ? luabind::detail::get_instance(m_state, -1) : nullptr;
        const T* const value = instance ? static_cast<const T*>(instance->get_instance(luabind::detail::registered_class<T>::id).first) : nullptr;
        lua_pop(m_state, 1);
        return value;
    }

private:
    u32 take_node() const
    {
        const u32 value = lua_type(m_state, -1) == LUA_TNUMBER ? u32(lua_tointeger(m_state, -1)) : Nav::Floor::None;
        lua_pop(m_state, 1);
        return value;
    }
};

// What the jobs of a smart terrain are called after (gulag_general.script), and what is done at them.
struct Job
{
    pcstr name;
    Pastime pastime;
    bool keeps_dark;
};
constexpr Job jobs[]{
    {"_campfire_point_", Pastime::Sits, true},
    {"_sleep_", Pastime::Sleeps, true},
    {"_animpoint_", Pastime::Stands, true},
    {"_sniper_", Pastime::Guards, true},
    {"_camper_", Pastime::Guards, true},
    {"_guard_", Pastime::Guards, false},
    {"_point_", Pastime::Guards, false},
    {"_walker_", Pastime::Walks, false},
    {"_collector_", Pastime::Walks, false},
    {"_patrol_", Pastime::Walks, false},
    {"_home_", Pastime::Walks, false},
};

// Moves him there when it is a place of this level near the one he has.
bool put(Member& member, const u32 node)
{
    constexpr float farthest = 150; // metres
    const CLevelGraph& level = ai().level_graph();
    if (!level.valid_vertex_id(node))
        return false;
    const Fvector place = level.vertex_position(node);
    if (place.distance_to_xz_sqr(member.appears) > _sqr(farthest))
        return false;
    member.appears = place;
    member.node = node;
    return true;
}

// The scripts put those who become real at the place of their job or where they stood last (bind_stalker.script,
// bind_monster.script, xr_gulag.script).
void place_by_scripts(const u16 terrain, Member& member)
{
    const ScriptTables scripts(GEnv.ScriptEngine->lua());
    if (!scripts.open("db"))
        return;
    if (terrain != no_one && scripts.go("smart_terrain_by_id") && scripts.go(terrain) && scripts.go("npc_info") && scripts.go(member.id))
    {
        const bool has_begun = scripts.truth("begin_job");
        if (!scripts.go("job"))
            return;
        const pcstr section = scripts.text("section");
        if (const auto job = std::ranges::find_if(jobs, [section](const Job& one) -> bool { return strstr(section, one.name); }); job != std::end(jobs))
        {
            member.pastime = job->pastime;
            member.keeps_dark = job->keeps_dark;
        }
        const auto* const task = has_begun ? nullptr : scripts.object<CALifeSmartTerrainTask>("alife_task");
        const CGameGraph& graph = ai().game_graph();
        if (task && task->has_place() && graph.valid_vertex_id(task->game_vertex_id()) &&
            graph.vertex(task->game_vertex_id())->level_id() == ai().level_graph().level_id() && put(member, task->level_vertex_id()))
            return;
    }
    else if (scripts.open("db") && scripts.go("offline_objects") && scripts.go(member.id) && put(member, scripts.node("level_vertex_id")))
        return;
    if (scripts.open("db") && scripts.go("spawned_vertex_by_id"))
        put(member, scripts.node(member.id));
}

class Simulation final : public Source
{
    const FarReader m_reader;

public:
    explicit Simulation(const CALifeSimulator& alife) : m_reader(alife) {}

    u32 discover(u16& after, const u32 most, const std::span<u16> found) const override { return m_reader.discover(after, most, found); }
    bool read(const u16 id, Report& report) const override { return m_reader.read(id, report); }
    u16 squad_of(const u16 member) const override { return m_reader.squad_of(member); }
    Look look(const u16 member) const override { return m_reader.look(member); }
    u32 members(const u16 id, const std::span<Member> found) const override
    {
        const u32 count = m_reader.members(id, found);
        for (Member& member : found.first(count))
            place_by_scripts(m_reader.terrain(member.id), member);
        return count;
    }
};

struct
{
    const CALifeSimulator* alife;
    u16 last_object;
} told{};

FarStage* stage() { return g_pGamePersistent && g_pGamePersistent->HasEffects() ? &g_pGamePersistent->Effects().far_life() : nullptr; }

// Nobody can be out of reach on a level this small.
bool has_far_places(const FarReader& reader)
{
    const Fbox& all = ai().level_graph().header().box();
    return all.vMin.distance_to_xz(all.vMax) > reader.online_distance();
}

void begin(FarStage& far_ones, const CALifeSimulator& alife)
{
    const FarReader reader(alife);
    if (!has_far_places(reader))
        return;
    std::vector<FarStage::FireAt> fires;
    for (const FarReader::Fire& fire : reader.camp_fires())
        fires.push_back({fire.id, fire.place});
    far_ones.begin(std::make_unique<Simulation>(alife), fires);
}

bool is_lit(const CAI_Stalker& person)
{
    const auto& things = person.inventory().m_all;
    return std::any_of(things.begin(), things.end(), [](const PIItem item) {
        const CTorch* const torch = smart_cast<const CTorch*>(item);
        return torch && torch->torch_active();
    });
}
} // namespace

namespace FarLifeGame
{
void Leave()
{
    told = {};
    if (FarStage* const far_ones = stage())
        far_ones->leave();
}

void Tell()
{
    FarStage* const far_ones = stage();
    if (!far_ones)
        return;
    const CALifeSimulator* const alife = ai().get_level_graph() ? ai().get_alife() : nullptr;
    if (const CALifeSimulator* const now = alife && alife->initialized() ? alife : nullptr; now != told.alife)
    {
        Leave();
        told.alife = now;
        if (now)
            begin(*far_ones, *now);
    }
    if (!far_ones->has_begun())
        return;

    constexpr u64 hour = 60 * 60 * 1000;
    const FarReader reader(*told.alife);
    far_ones->tell({reader.player(), reader.online_distance(), float(Level().GetGameTime() / hour % 24), env::frame().weather.far_plane, CZoneCampfire::rain_puts_out});

    for (const CZoneCampfire* const fire : CZoneCampfire::all())
        far_ones->tell_fire(fire->ID(), fire->is_on());
    constexpr u32 objects_a_frame = 16;
    if (far_ones->is_dark())
        told.last_object = g_pGameLevel->Objects.o_follow(told.last_object, objects_a_frame, [&](IGameObject& object) {
            if (const CAI_Stalker* const person = smart_cast<CAI_Stalker*>(&object))
                far_ones->tell_torch(person->ID(), person->g_Alive() && is_lit(*person));
        });
}
} // namespace FarLifeGame
