// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the scripts know of a squad has one owner each, over small worlds of Lua: the lists of the terrains follow its
// smart_id (dead_air_x64_squad_lists.script), what it is to the player is asked of its people and what a game began with of
// its save (dead_air_x64_relations.script), and who is a companion of the player goes by its table (axr_companions.script).
#include "xrCore/stdafx.h"

#include "check.h"

#include <lua.hpp>

#include <string>

namespace
{
constexpr const char* board_world = R"lua(
    smart_terrain = {smart_terrain_squad_count = function(squads)
        local count = 0
        for _, squad in pairs(squads) do count = count + (squad.led and 0 or 1) end
        return count
    end}

    Board, Squad = {}, {}
    Board.__index, Squad.__index = Board, Squad
    sim_board, sim_squad_scripted = {simulation_board = Board}, {sim_squad_scripted = Squad}
    function Board:register_smart(terrain) self.smarts[terrain.id] = {smrt = terrain, squads = {}, population = 0} end
    function Board:assign_squad_to_smart(squad, id)
        local old_id = squad.smart_id
        squad.smart_id = nil
        if old_id then self.smarts[old_id].squads[squad.id] = nil end
        squad:assign_smart(id and self.smarts[id].smrt, old_id)
        local row = self.smarts[id]
        if row and not row.squads[squad.id] then
            row.squads[squad.id] = squad
            row.population = row.population + 1
        end
    end
    function Squad:assign_smart(terrain) if terrain then self.smart_id = terrain.id end end
    function Squad:create_npc(terrain) self.smart_id = terrain.id end
    SIMBOARD = setmetatable({smarts = {}}, Board)
)lua";

constexpr const char* board_proof = R"lua(
    on_game_start()
    for id = 1, 3 do SIMBOARD:register_smart({id = id}) end
    local squad = setmetatable({id = 50}, Squad)
    local function places()
        local listed = ""
        for id, row in ipairs(SIMBOARD.smarts) do
            if row.squads[squad.id] then listed = listed .. id .. ":" .. row.population end
        end
        return listed
    end

    squad:create_npc({id = 1})
    assert(places() == "1:1", "it is where it was made")
    squad.led = true
    assert(places() == "1:0", "whom a script leads takes no place")
    squad:assign_smart({id = 2}, 1)
    assert(places() == "2:0", "it has left as it sets out")
    squad.led = false
    SIMBOARD:assign_squad_to_smart(squad, 3)
    assert(places() == "3:1", "the board counts it once")
    SIMBOARD:assign_squad_to_smart(squad, nil)
    assert(places() == "", "and it is nowhere")
)lua";

constexpr const char* relations_world = R"lua(
    local files = {
        ["system.ltx"] = {game_relations = {communities = "actor, 0, loners, 1, bandits, 2", goodwill_enemy = "-2000",
            goodwill_neutal = "0", goodwill_friend = "2000"}},
        ["dead_air_x64_relations.ltx"] = {goodwill_to_player = {loners = "50"}, goodwill_to_player_survival = {}},
    }
    function ini_file(name)
        local rows = files[name]
        return {
            line_exist = function(_, section, key) return rows[section] ~= nil and rows[section][key] ~= nil end,
            r_string = function(_, section, key) return rows[section][key] end,
            line_count = function() return 0 end,
        }
    end
    function system_ini() return ini_file("system.ltx") end

    links, liking, state, callbacks = {loners = 0, bandits = -900}, {loners = 75, bandits = 0}, {}, {}
    local function of_factions(person) return links[person.faction] + liking[person.faction] end
    person = {id = 201, group_id = 50, faction = "loners", clsid = function() end, alive = function() return true end,
        community = function(self) return self.faction end}
    relation_registry = {
        community_relation = function(from) return links[from] or 0 end,
        community_goodwill = function(from) return liking[from] or 0 end,
        first_community_relation = function() return 0 end,
        get_general_goodwill_between = function() return person.thinks or of_factions(person) end,
        relation_type = function(value) return value < -999 and 2 or value < 999 and 1 or 0 end,
    }
    game_object = {friend = 0, neutral = 1, enemy = 2}

    Squad = {
        squad_members = function() local one = {id = 201} return function() local now = one one = nil return now end end,
        set_squad_relation = function(_, level) person.thinks = level end,
        get_squad_community = function() return "loners" end,
    }
    squad = setmetatable({id = 50, player_id = "loners", relationship = "neutral", sympathy = 0.5}, {__index = Squad})
    sim_squad_scripted, game_relations = {sim_squad_scripted = Squad}, {}
    alun_utils, is_squad_monster = {}, {}
    db = {actor = {id = function() return 0 end}, storage = {}, goodwill = {sympathy = {}}}
    local objects = {[50] = squad, [201] = person}
    function alife_object(id) return objects[id] end
    function alife() return {actor = function() return {id = 0, community = function() return "actor" end} end} end
    function IsStalker() return true end
    function IsSurvivalMode() return false end
    alife_storage_manager = {get_state = function() return state end}
    function has_alife_info() return begun end
    function RegisterScriptCallback(name, called) callbacks[name] = called end
    function UnregisterScriptCallback(name) callbacks[name] = nil end
)lua";

constexpr const char* relations_proof = R"lua(
    on_game_start()
    local function level() return game_relations.get_squad_goodwill_to_actor_by_id(50) end
    assert(level() == "neutral", "as its section says")
    squad:set_squad_relation("enemy")
    assert(person.thinks == -2000 and level() == "enemy", "its people shoot, and everybody is told so")
    squad:set_squad_relation()
    assert(person.thinks == 0 and level() == "neutral", "back to what its section says")
    assert(game_relations.ENEMIES == -2000 and game_relations.FRIENDS == 2000)

    assert(db.goodwill.sympathy[201] == 0.5, "of his squad")
    db.goodwill.sympathy[201] = 0.25
    assert(db.goodwill.sympathy[201] == 0.25, "what a script gives him goes before it")

    assert(first_goodwill("loners") == 50, "an older save: as is usual")
    callbacks.on_game_load()
    begun = true
    callbacks.actor_on_update()
    liking.loners, links.bandits = -300, 500
    assert(first_goodwill("loners") == 75 and first_relation("bandits", "actor") == -900, "what this game began with")
    assert(not callbacks.actor_on_update, "it begins once")
)lua";

constexpr const char* companions_world = R"lua(
    function ini_file() return {r_bool_ex = function() return false end} end
    people = {}
    for id = 201, 202 do people[id] = {id = id, group_id = 50, marks = {}} end
    local squad = {id = 50, squad_members = function()
        local id = 200
        return function()
            id = id + 1
            return people[id] and {id = id, object = people[id]} or nil
        end
    end}
    function get_story_squad() return squad end
    alife_storage_manager = {get_se_obj_state = function(person) return person.marks end}
    -- The base functions know the first of the two, who is online.
    xr_effects = {
        add_task_companion = function()
            companion_squads[50], non_task_companions[201], people[201].marks.companion = squad, true, true
        end,
        remove_task_companion = function() companion_squads[50], people[201].marks.companion = nil, nil end,
    }
)lua";

constexpr const char* companions_proof = R"lua(
    on_game_start()
    local first, second = people[201].marks, people[202].marks
    xr_effects.add_task_companion(nil, nil, {"guides"})
    assert(first.companion and second.companion, "all of them are marked")
    assert(get_companion_count() == 0, "people of a task take no place")
    xr_effects.remove_task_companion(nil, nil, {"guides"})
    assert(not first.companion and not second.companion and not second.companion_cannot_dismiss, "and none is left")
    assert(get_companion_count() == 0)
)lua";

// The world, the script over it, the proof.
void prove(const char* world, const std::string& script, const char* proof)
{
    const std::string file =
        GRIZZLY_TESTS_FOLDER "/../../packaging/dead-air-x64/compatibility/gamedata/scripts/" + script + ".script";
    lua_State* const state = luaL_newstate();
    luaL_openlibs(state);
    const bool is_proven = !luaL_dostring(state, world) && !luaL_dofile(state, file.c_str()) && !luaL_dostring(state, proof);
    CHECK(is_proven, "%s", is_proven ? "" : lua_tostring(state, -1));
    lua_close(state);
}
} // namespace

TEST(squad_scripts, the_lists_of_the_terrains_follow_the_squad)
{
    prove(board_world, "dead_air_x64_squad_lists", board_proof);
}

TEST(squad_scripts, what_it_is_to_the_player_is_asked_of_its_people)
{
    prove(relations_world, "dead_air_x64_relations", relations_proof);
}

TEST(squad_scripts, companions_go_by_their_squad) { prove(companions_world, "axr_companions", companions_proof); }
