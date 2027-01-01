// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The Lua side of people and the player's weapon (dead_air_x64_ai_social.script), run with the shipped numbers over a small
// world of Lua: people who keep what the script does with them, the parts of the base scripts it wraps, a clock of its own.
#include "xrCore/stdafx.h"

#include "check.h"
#include "creature/da_ai_social_rules.h"
#include "player/WeaponPosture.h"

#include <lua.hpp>

#include <string>
#include <vector>

namespace
{
// The engine's part: time, places, objects, settings, the planner of a person.
constexpr const char* engine_part = R"lua(
    local config, script_path = ...

    clock = 0
    function time_global() return clock end
    features = {social = true}
    function ai_feature_enabled(name) return features[name] == true end
    function printf(...) error(string.format(...)) end

    local place = {}
    place.__index = place
    function vector() return setmetatable({x = 0, y = 0, z = 0}, place) end
    function place:set(x, y, z)
        if type(x) == "table" then x, y, z = x.x, x.y, x.z end
        self.x, self.y, self.z = x, y, z
        return self
    end
    function place:sub(other)
        self.x, self.y, self.z = self.x - other.x, self.y - other.y, self.z - other.z
        return self
    end
    function place:dotproduct(other) return self.x * other.x + self.y * other.y + self.z * other.z end
    function place:distance_to_sqr(other)
        local x, y, z = self.x - other.x, self.y - other.y, self.z - other.z
        return x * x + y * y + z * z
    end
    function place:distance_to(other) return math.sqrt(self:distance_to_sqr(other)) end
    function at(x, z) return vector():set(x, 0, z) end
    function vector_rotate_y(v, degrees)
        local c, s = math.cos(math.rad(degrees)), math.sin(math.rad(degrees))
        return vector():set(v.x * c - v.z * s, v.y, v.x * s + v.z * c)
    end

    -- Every place asked for is a vertex of the level.
    local vertices = {}
    local function vertex_of(where)
        vertices[#vertices + 1] = vector():set(where)
        return #vertices
    end
    level = {
        vertex_position = function(vertex) return vertices[vertex] end,
        object_by_id = function(id) return db.storage[id] and db.storage[id].object end,
        vertex_in_direction = function(vertex, way, metres)
            local from, length = vertices[vertex], math.sqrt(way.x * way.x + way.z * way.z)
            return vertex_of(at(from.x + way.x / length * metres, from.z + way.z / length * metres))
        end,
    }
    function device() return {cam_dir = at(0, 1), cam_pos = at(0, 0)} end

    -- A file of settings read from text.
    function settings(text)
        local sections, current = {}, nil
        for line in string.gmatch(text, "[^\r\n]+") do
            line = string.match(string.gsub(line, ";.*$", ""), "^%s*(.-)%s*$")
            local name = string.match(line, "^%[([^%]]+)%]")
            if name then
                current = {}
                sections[name] = current
            elseif current and line ~= "" then
                local key, value = string.match(line, "^(%S+)%s*=%s*(.-)$")
                current[#current + 1] = {key or line, value or ""}
            end
        end
        local ini = {}
        function ini:section_exist(section) return sections[section] ~= nil end
        function ini:line_count(section) return #sections[section] end
        function ini:r_line(section, index) return true, unpack(sections[section][index + 1]) end
        function ini:r_string_ex(section, key)
            for _, row in ipairs(sections[section] or {}) do
                if row[1] == key then return row[2] end
            end
        end
        function ini:line_exist(section, key) return ini:r_string_ex(section, key) ~= nil end
        return ini
    end
    local shipped = settings(config)
    function system_ini() return shipped end

    -- Which recordings there are: folder and path -> how many.
    recordings = {}
    function getFS()
        return {exist = function(_, _, name)
            for path, count in pairs(recordings) do
                if name == path .. "1.ogg" and count > 0 then return {} end
            end
        end}
    end
    function sound_object() return {length = function() return 1000 end} end
    captions = {}
    closecaption = {sound = function(name) captions[#captions + 1] = name end}

    function class(name)
        local made = {}
        made.__index = made
        getfenv(2)[name] = setmetatable(made, {__call = function(_, ...)
            local object = setmetatable({}, made)
            object:__init(...)
            return object
        end})
        return function(base)
            for key, value in pairs(base) do made[key] = value end
        end
    end
    function super() end
    local function nothing() end
    property_evaluator = {}
    action_base = {initialize = nothing, execute = nothing, finalize = nothing, add_effect = nothing}
    function action_base:add_precondition(need)
        self.needs = self.needs or {}
        self.needs[need[1]] = need[2]
    end
    function world_property(id, value) return {id, value} end

    danger_object = {attacked = 0, hit = 1, sound = 2, grenade = 3}
    function danger_of(source, kind)
        return {object = function() return source end, type = function() return kind or danger_object.attacked end}
    end

    move = {stand = 1, walk = 2, line = 3, standing = 4}
    anim = {free = 1, danger = 2}
    snd_type = {talk = 1}
    game_object = {level_path = 1, friend = 0, neutral = 1, enemy = 2}
    stalker_ids = {property_alive = 1, property_enemy = 2, property_danger = 3, property_anomaly = 4,
        da_property_social = 0x00DA0020, da_action_social = 0x00DA0120}
    xr_actions_id = {alife = 10, stohe_meet_base = 20, state_mgr = 30, corpse_exist = 40, wounded_exist = 50}

    db = {storage = {}, used_level_vertex_ids = {}, OnlineStalkers = {}}
    callbacks = {}
    function RegisterScriptCallback(name, fn) callbacks[name] = fn end

    local member = {}
    member.__index = member
    function member:id() return self.number end
    function member:alive() return not self.dead end
    function member:position() return vector():set(self.place) end
    function member:level_vertex_id() return vertex_of(self.place) end
    function member:character_community() return self.community end
    function member:has_info(name) return name == "npcx_is_companion" and self.companion == true end
    function member:relation() return self.friend and game_object.friend or game_object.neutral end
    function member:see() return not self.blind end
    function member:is_talking() return self.talking == true end
    function member:enable_talk() self.talks = true end
    function member:disable_talk() self.talks = false end
    function member:stop_talk() self.talking = false end
    function member:best_enemy() return self.enemy end
    function member:best_danger() return self.danger end
    function member:best_weapon() return self.gun end
    function member:active_item() return self.gun end
    function member:weapon_unstrapped() return self.gun ~= nil end
    function member:accessible() return true end
    function member:set_path_type() end
    function member:set_detail_path_type() end
    function member:set_desired_position() end
    function member:set_desired_direction() end
    function member:motivation_action_manager() return self.manager end
    function member:ai_social_person(kind, last, follow) self.told = {kind = kind, last = last, follow = follow} end
    function member:ai_social_warned() self.warned = self.warned + 1 end
    function member:ai_social_fights() return false end
    function member:force_set_goodwill(value) self.goodwill = value end
    function member:ai_glance(object, seconds) self.glance = object and seconds or nil end
    function member:sound_prefix(folder)
        if not folder then return self.voice end
        self.voice = folder
    end
    function member:add_sound(path, _, _, _, _, id)
        self.sounds[id] = self.voice .. path
        return recordings[self.voice .. path] or 0
    end
    function member:play_sound(id) self.said[#self.said + 1], self.sounding = self.sounds[id], true end
    function member:active_sound_count() return self.sounding and 1 or 0 end
    function member:set_sound_mask() self.sounding = false end
    function member:set_trader_global_anim(motion) self.motion = motion end
    function member:has_trader_anim(name) return self.motions == nil or self.motions[name] == true end
    function member:set_trader_head_anim(motion) self.head = motion end
    function member:set_trader_sound(sound) self.said[#self.said + 1] = sound end

    function object(id, given)
        local npc = setmetatable({number = id, place = at(0, 5), community = "stalker", voice = "voices\\one\\",
            sounds = {}, said = {}, warned = 0, talks = true}, member)
        for key, value in pairs(given or {}) do npc[key] = value end
        npc.manager = {
            evaluators = {}, actions = {},
            add_evaluator = function(self, property, evaluator)
                evaluator.object = npc
                self.evaluators[property] = evaluator
            end,
            add_action = function(self, number, action)
                action.object = npc
                self.actions[number] = action
            end,
            action = function(self, number) return self.actions[number] end,
        }
        for _, number in ipairs({10, 21, 32, 40, 50}) do
            npc.manager.actions[number] = {add_precondition = action_base.add_precondition}
        end
        db.storage[id] = {object = npc}
        return npc
    end
    function IsStalker(npc) return not npc.trader end
    function IsWeapon(item) return item ~= nil end
)lua";

// The base scripts' part: what the script calls and what it wraps, as small as it can be and as the originals behave.
constexpr const char* scripts_part = R"lua(
    local config, script_path = ...

    modules = {stype_stalker = 0}
    schemes = {}
    function LoadScheme(file, scheme) schemes[scheme] = file end
    lives, squads, arena = {}, {}, false -- what the life says of a person; false: it does not know him
    xms = {life = {person = function(id)
        if lives[id] ~= false then return lives[id] or {class = "free"} end
    end}}
    function get_object_squad(npc) return squads[npc:id()] end
    game_relations = {ENEMIES = -1000}
    xr_conditions = {bar_arena_actor_fight = function() return arena end}
    local tasks = {task_info = {}}
    task_manager = {get_task_manager = function() return tasks end}
    xr_wounded = {is_wounded = function(npc) return npc.wounded == true end}
    xr_abuse = {set_abuse = function(npc, value) npc.abused = value end}
    xr_combat_ignore = {fighting_with_actor_npcs = {}}
    function xr_combat_ignore.ignore_enemy_by_overrides(npc) return npc.peaceful == true end
    mob_sound = {pick_sound_from_set = function(set) return set end}
    state_lib = {states = {}}
    state_mgr_animation_list = {animations = {}}
    state_mgr = {no_idle_alife_ids = {}}
    function state_mgr.set_state(npc, state) npc.state = state end
    utils = {}
    function utils.send_to_nearest_accessible_vertex(npc, vertex)
        npc.goal = level.vertex_position(vertex)
        return vertex
    end

    xr_logic = {}
    function xr_logic.assign_storage_and_bind(npc, ini, scheme, section, temp)
        local st = db.storage[npc:id()]
        if not st[scheme] then
            st[scheme] = {}
            social.add_to_binder(npc, ini, scheme, section, st[scheme], temp)
        end
        return st[scheme]
    end
    function xr_logic.issue_event() end

    xr_meet = {evaluator_contact = {}}
    function xr_meet.evaluator_contact:evaluate() return "met" end
    -- It opens or closes the talk only when the meeting's answer has changed.
    function xr_meet.process_npc_usability(npc) if not npc.settled then npc:enable_talk() end end
    function xr_meet.is_meet() return false end

    xr_danger = {evaluator_danger = {}}
    function xr_danger.evaluator_danger:evaluate()
        db.storage[self.object:id()].danger_flag = self.object.danger ~= nil
        return self.object.danger ~= nil
    end

    mob_trader = {mob_trader = {}}
    mob_trader.mob_trader.__index = mob_trader.mob_trader
    function mob_trader.mob_trader:reset_scheme() self.object:set_trader_global_anim("idle") end
    function mob_trader.mob_trader:select_global_animation() return "idle" end
    function mob_trader.mob_trader:on_global_anim_request() self.object:set_trader_global_anim("idle") end
    function mob_trader.mob_trader:on_head_anim_request() self.object:set_trader_head_anim("talk_0") end

    -- Stories of four phrases, said in turns by the teller and one who listens. A phrase sounds until end_phrase().
    told_phrases = {}
    local theme = {stop = function(_, id) db.storage[id].object.sounding = false end}
    xr_sound = {sound_table = {}}
    function end_phrase() for id in pairs(xr_sound.sound_table) do xr_sound.sound_table[id] = nil end end

    sound_manager = {sound_manager = {}}
    local sounds = sound_manager.sound_manager
    sounds.__index = sounds
    function sounds:set_storyteller(id) self.storyteller = id end
    function sounds:set_story(name) self.story = {name = name, next_phrase = 0, max_phrase_count = 3} end
    function sounds:is_finished() return not self.story or self.story.next_phrase > self.story.max_phrase_count end
    function sounds:unregister_npc(id)
        if self.last_playing_npc == id and xr_sound.sound_table[id] then
            self.story = nil
            xr_sound.sound_table[id] = nil
        end
        for index, one in ipairs(self.npc) do
            if one.npc_id == id then
                table.remove(self.npc, index)
                break
            end
        end
    end
    function sounds:update()
        if xr_sound.sound_table[self.last_playing_npc] then return end
        local phrase, who = self.story.next_phrase, self.storyteller
        if phrase % 2 == 1 then
            for _, one in ipairs(self.npc) do
                if one.npc_id ~= self.storyteller then who = one.npc_id end
            end
        end
        self.story.next_phrase, self.last_playing_npc = phrase + 1, who
        xr_sound.sound_table[who] = theme
        told_phrases[#told_phrases + 1] = who .. ":" .. phrase
    end

    sr_camp = {CCampManager = {}}
    local camps = sr_camp.CCampManager
    camps.__index = camps
    function camps:update()
        if not self.sound_manager:is_finished() then self.sound_manager:update() end
    end
    function camps:set_story()
        self.sound_manager:set_storyteller(self.director)
        self.sound_manager:set_story("another story")
        self.sound_manager_started = true
    end
    function camps:unregister_npc(id)
        if self.director == id then
            self.sound_manager_started, self.active_state_time, self.director = false, 0, nil
            self.active_state = "idle"
        end
        db.storage[id].registred_camp, self.npc[id] = nil, nil
        self.sound_manager:unregister_npc(id)
    end
    bind_camp = {camps = {}}
    function sit_down(camp, id)
        camp.npc[id] = {state = camp.active_state, story = 2, guitar = 1, harmonica = 1, idle = 1}
        for _ = 1, 2 do table.insert(camp.sound_manager.npc, {npc_id = id}) end
        db.storage[id].registred_camp = camp.object:id()
    end
    function camp_of(zone, ...)
        local camp = setmetatable({object = {id = function() return zone end}, npc = {}, active_state = "idle",
            active_state_time = 0, timeout = 0, sound_manager_started = true}, camps)
        camp.sound_manager = setmetatable({id = "camp" .. zone, npc = {}}, sounds)
        bind_camp.camps[zone] = {camp = camp}
        for _, id in ipairs({...}) do sit_down(camp, id) end
        return camp
    end

    social = setmetatable({}, {__index = _G})
    local chunk = assert(loadfile(script_path))
    setfenv(chunk, social)
    chunk()
    social.on_game_start()

    db.actor = object(0, {place = at(0, 0), community = "actor"})

    -- A stalker with a logic, as the scripts spawn him.
    function person(id, given, logic)
        logic = logic or {}
        local npc, st = object(id, given), db.storage[id]
        local scheme = logic.scheme or "walker"
        st.active_scheme, st.section_logic = scheme, logic.section or "logic"
        st.ini_filename = logic.file or "<customdata>"
        st.ini = settings(logic.text or "[logic]")
        st[scheme] = {base_action = "sit", description = "sit"}
        st.meet = {meet_section = logic.meet, meet_manager = {}}
        db.OnlineStalkers[#db.OnlineStalkers + 1] = id
        social.setup_generic_scheme(npc, st.ini, "da_social", "logic", modules.stype_stalker, {})
        social.configure_actions(npc)
        social.reset_generic_scheme(npc)
        callbacks.npc_on_net_spawn(npc)
        return npc
    end

    -- Whether the body is with the script, and one update of the planner: the operator runs while the evaluator says so.
    function plays(npc)
        return npc.manager.evaluators[stalker_ids.da_property_social]:evaluate()
    end
    function think(npc)
        local action, plays_now = npc.manager.actions[stalker_ids.da_action_social], plays(npc)
        if plays_now and not npc.playing then action:initialize() end
        if plays_now then action:execute() elseif npc.playing then action:finalize() end
        npc.playing = plays_now
    end
    function pass(seconds)
        for _ = 1, math.floor(seconds * 10 + 0.5) do
            clock = clock + 100
            callbacks.actor_on_update()
            for _, id in ipairs(db.OnlineStalkers) do
                if db.storage[id] then think(db.storage[id].object) end
            end
            for _, bound in pairs(bind_camp.camps) do bound.camp:update() end
        end
    end
    -- One call of the engine: from the step before to this one.
    function step(npc, role, to, from, temper, cause, about)
        social.on_social_step(npc, social.ROLE[role], to, from, social.TEMPER[temper or "careful"],
            social.CAUSE[cause or "sights"], about or 65535)
    end
    function done(npc, from) step(npc, "none", 0, from) end
    function common_voice(folder)
        for _, path in ipairs({[[talk\use\no_weapon_]], [[threat\drop_weapon\dropweapon_]], [[threat\back_off\backoff_]],
            [[reactions\story\fear_]], [[states\meet\meet_wait_]], [[talk\use\abuse_]]}) do
            recordings[folder .. path] = 1
        end
    end
)lua";

struct World
{
    lua_State* state{luaL_newstate()};

    World()
    {
        luaL_openlibs(state);
        lua_pushcfunction(state, [](lua_State* L) {
            const bool ok = lua_toboolean(L, 1);
            CHECK(ok, "%s", lua_tostring(L, 2));
            return 0;
        });
        lua_setglobal(state, "check");

        const std::string gamedata = GRIZZLY_TESTS_FOLDER "/../../packaging/dead-air-x64/compatibility/gamedata/";
        std::string settings;
        for (const char* const shipped : {"configs/dead_air_x64_ai.ltx", "configs/engine/drawn_weapon.ltx"})
            settings += run(
                "local file = assert(io.open((...), 'rb')) local text = file:read('*a') file:close() return text .. '\\n'",
                {gamedata + shipped});
        const std::vector<std::string> given{settings, gamedata + "scripts/dead_air_x64_ai_social.script"};
        run(engine_part, given);
        run(scripts_part, given);
    }
    ~World() { lua_close(state); }

    std::string run(const char* chunk, const std::vector<std::string>& arguments = {})
    {
        lua_settop(state, 0);
        int status = luaL_loadstring(state, chunk);
        if (!status)
        {
            for (const std::string& argument : arguments)
                lua_pushlstring(state, argument.data(), argument.size());
            status = lua_pcall(state, int(arguments.size()), 1, 0);
        }
        size_t size = 0;
        const char* text = lua_tolstring(state, -1, &size);
        CHECK(!status, "%s", text ? text : "an error that is no text");
        return !status && text ? std::string(text, size) : std::string();
    }
};
} // namespace

TEST(social_script, the_values_are_those_of_the_engine)
{
    struct Named
    {
        const char* set;
        const char* name;
        u32 value;
    };
    using namespace DaAi::Social;
    const std::vector<Named> values{
        {"POSTURE", "away", u32(posture::Kind::away)}, {"POSTURE", "drawn", u32(posture::Kind::drawn)},
        {"POSTURE", "muzzle", u32(posture::Kind::muzzle)}, {"POSTURE", "sights", u32(posture::Kind::sights)},
        {"POSTURE", "glass", u32(posture::Kind::glass)},
        {"TOOL", "none", u32(posture::Tool::none)}, {"TOOL", "firearm", u32(posture::Tool::firearm)},
        {"TOOL", "blade", u32(posture::Tool::blade)}, {"TOOL", "grenade", u32(posture::Tool::grenade)},
        {"TOOL", "glass", u32(posture::Tool::glass)},
        {"PERSON", "none", u32(Person::none)}, {"PERSON", "ordinary", u32(Person::ordinary)},
        {"PERSON", "guard", u32(Person::guard)}, {"PERSON", "trader", u32(Person::trader)},
        {"PERSON", "companion", u32(Person::companion)},
        {"ROLE", "none", u32(Role::none)}, {"ROLE", "threatened", u32(Role::threatened)}, {"ROLE", "mate", u32(Role::mate)},
        {"ROLE", "bystander", u32(Role::bystander)}, {"ROLE", "guard", u32(Role::guard)},
        {"ROLE", "followed", u32(Role::followed)},
        {"STEP", "calm", u32(Step::calm)}, {"STEP", "notice", u32(Step::notice)}, {"STEP", "word", u32(Step::word)},
        {"STEP", "stand", u32(Step::stand)}, {"STEP", "unwatched", u32(Step::unwatched)}, {"STEP", "fight", u32(Step::fight)},
        {"FOLLOW", "calm", u32(Follow::calm)}, {"FOLLOW", "glance", u32(Follow::glance)},
        {"FOLLOW", "look", u32(Follow::look)}, {"FOLLOW", "word", u32(Follow::word)},
        {"FOLLOW", "demand", u32(Follow::demand)}, {"FOLLOW", "turn_away", u32(Follow::turn_away)},
        {"FOLLOW", "answer", u32(Follow::answer)},
        {"TEMPER", "bold", u32(Temper::bold)}, {"TEMPER", "careful", u32(Temper::careful)},
        {"TEMPER", "frightened", u32(Temper::frightened)},
        {"CAUSE", "none", u32(Cause::none)}, {"CAUSE", "muzzle", u32(Cause::muzzle)}, {"CAUSE", "sights", u32(Cause::sights)},
        {"CAUSE", "grenade", u32(Cause::grenade)}, {"CAUSE", "shot", u32(Cause::shot)}, {"CAUSE", "blade", u32(Cause::blade)},
        {"CAUSE", "following", u32(Cause::following)}, {"CAUSE", "crowding", u32(Cause::crowding)},
        {"CAUSE", "staring", u32(Cause::staring)}, {"CAUSE", "mate", u32(Cause::mate)}, {"CAUSE", "called", u32(Cause::called)},
    };
    World world;
    for (const Named& named : values)
        world.run("local set, name, value = ... check(social[set][name] == tonumber(value), set .. '.' .. name)",
            {named.set, named.name, std::to_string(named.value)});
    const std::string count = world.run(R"(
        local count = 0
        for _, set in ipairs({"POSTURE", "TOOL", "PERSON", "ROLE", "STEP", "FOLLOW", "TEMPER", "CAUSE"}) do
            for _ in pairs(social[set]) do count = count + 1 end
        end
        return tostring(count)
    )");
    CHECK(count == std::to_string(values.size()), "the script names %s values", count.c_str());
    // the script lets a bystander go at the step it calls a word
    static_assert(u32(Onlooker::leaves) == u32(Step::word));
}

TEST(social_script, everybody_is_told_of_once_he_is_spawned)
{
    World world;
    world.run(R"(
        local PERSON = social.PERSON
        local function told(name, npc, kind, last, follow)
            check(npc.told == nil, name .. ": not before the engine has given him his state")
            callbacks.actor_on_update()
            clock = clock + 1000
            check(npc.told ~= nil, name .. ": told at the next tick")
            local is = npc.told
            check(is.kind == kind and is.last == last and is.follow == follow, string.format("%s: %d, %d, %s", name,
                is.kind, is.last, tostring(is.follow)))
        end
        told("a walker", person(1), PERSON.ordinary, 5, true)
        told("at a fire", person(2, nil, {scheme = "animpoint"}), PERSON.ordinary, 5, false)
        told("a companion", person(3, {companion = true}), PERSON.companion, 2, false)
        told("a trader", person(4, nil, {text = "[logic]\ntrade = misc\\trade.ltx"}), PERSON.trader, 4, false)
        told("a guard", person(5, nil, {section = "logic@base_guard_1"}), PERSON.guard, 5, false)
        lives[6] = {class = "tethered"}
        told("of the story", person(6), PERSON.ordinary, 4, false)
        task_manager.get_task_manager().task_info.some_task = {task_giver_id = 7}
        told("a giver of a task", person(7), PERSON.ordinary, 4, false)
        lives[8] = {class = "fixed"}
        told("a job of his own", person(8), PERSON.ordinary, 4, false)
        lives[9] = {class = "household"}
        told("of a base", person(9), PERSON.ordinary, 5, true)
        lives[10] = false
        local newcomer = person(10)
        told("not known to the life yet", newcomer, PERSON.ordinary, 4, false)
        lives[10], newcomer.told = nil, nil
        told("known to it a moment later", newcomer, PERSON.ordinary, 5, true)
        told("in a scene", person(11, nil, {scheme = "remark"}), PERSON.none, 0, false)
        for index, community in ipairs({"zombied", "monolith", "arena_enemy"}) do
            told(community, person(11 + index, {community = community}), PERSON.none, 0, false)
        end
        local kept_out = person(15, {peaceful = true})
        told("kept out of combat by his logic", kept_out, PERSON.ordinary, 4, true)
        kept_out.peaceful = false
        step(kept_out, "mate", 1, 0, "bold", "mate", 1)
        check(kept_out.told.last == 5, "he is told of again when he takes a part")
        done(kept_out, 1)
        arena = true
        told("while the player fights in the arena", person(16), PERSON.none, 0, false)
    )");
}

TEST(social_script, who_stands_by_one_that_is_killed_does_not_go_back_to_his_seat)
{
    World world;
    world.run(R"(
        local killed, mate, blind, stranger = person(1), person(2), person(3, {blind = true}), person(4)
        pass(0.2)
        step(killed, "threatened", 3, 0, "bold", "sights")
        step(mate, "mate", 3, 0, "bold", "mate", 1)
        step(blind, "mate", 1, 0, "bold", "mate", 1)
        step(stranger, "bystander", 1, 0, "bold", "sights", 1)
        killed.dead = true
        callbacks.npc_on_death_callback(killed, stranger)
        check(not mate.goodwill, "the player has not done it")
        callbacks.npc_on_death_callback(killed, db.actor)
        check(mate.goodwill == -1000, "the player is his enemy")
        check(not blind.goodwill and not stranger.goodwill, "but of nobody who has not seen it or stood by him")
        callbacks.npc_on_death_callback(killed)
    )");
}

TEST(social_script, a_step_moves_the_body_as_his_work_and_his_temper_allow)
{
    World world;
    world.run(R"(
        local walker, sitter = person(1), person(2, nil, {scheme = "animpoint"})
        pass(0.2)
        for number, npc in ipairs({walker, sitter}) do
            step(npc, "threatened", 1, 0, "careful", "sights")
            check(plays(npc) == (number == 1), "who sits stays in his seat at the first step")
            step(npc, "threatened", 2, 1, "careful", "sights")
            check(plays(npc) == (number == 1), "and at the second")
        end
        check(walker.glance == nil and sitter.glance == 0, "he looks with the head instead, until it is over")
        pass(0.1)
        check(walker.state == "da_social_look" and not walker.goal, "the walker stands and looks")

        step(sitter, "threatened", 3, 2, "careful", "sights")
        check(sitter.glance == nil and plays(sitter), "at the third step he gets up")
        pass(0.1)
        check(sitter.state == "da_social_back" and sitter.goal.z > sitter.place.z + 5, "and backs away from the player")
        step(sitter, "threatened", 4, 3, "careful", "sights")
        pass(0.1)
        check(sitter.state == "run", "unwatched he goes")
        sitter.place = sitter.goal
        pass(0.1)
        check(sitter.state == "da_social_look", "and turns round where he has come to")
        done(sitter, 4)
        pass(1)
        check(plays(sitter), "he looks at the player for a while")
        pass(6)
        check(not plays(sitter), "and goes back to his seat")
        check(next(db.used_level_vertex_ids) == nil, "no place is kept")

        done(walker, 2)
        check(not plays(walker), "a word leaves nothing behind")
        step(walker, "threatened", 1, 0, "bold", "shot")
        step(walker, "threatened", 3, 1, "bold", "shot")
        pass(0.1)
        check(walker.state == "da_social_start", "a shot makes him start")
        pass(1.5)
        check(walker.state == "threat_na", "then he aims")
        xr_combat_ignore.fighting_with_actor_npcs[1] = true
        db.storage[1].enemy_id = 0
        step(walker, "threatened", 5, 3, "bold", "shot")
        check(not plays(walker), "the fight is the engine's")
        done(walker, 5)
        check(plays(walker), "after it he settles")
        check(not xr_combat_ignore.fighting_with_actor_npcs[1] and not db.storage[1].enemy_id, "and is no enemy to anybody")
        pass(7)

        step(walker, "threatened", 2, 0, "careful", "muzzle")
        pass(0.1)
        check(walker.state == "da_social_walk" and math.abs(walker.goal.x) > 1.4, "he steps out of the line")
        walker.place = walker.goal
        pass(0.1)
        walker.goal = nil
        step(walker, "threatened", 2, 2, "frightened", "muzzle")
        pass(0.1)
        check(walker.state == "da_social_look" and not walker.goal, "once in a ladder")
        done(walker, 2)

        for _, way in ipairs({"wounded", "talking"}) do
            step(walker, "threatened", 3, 0, "frightened", "sights")
            check(plays(walker), "hands up")
            walker[way] = true
            check(not plays(walker), way .. " goes first")
            walker[way] = nil
            done(walker, 3)
        end
    )");
}

TEST(social_script, who_keeps_his_place_never_walks)
{
    World world;
    world.run(R"(
        lives[2] = {class = "tethered"}
        local trader = person(1, {gun = {}}, {text = "[logic]\ntrade = misc\\trade.ltx"})
        local kept, caller = person(2), person(3)
        pass(0.2)
        for _, npc in ipairs({trader, kept}) do
            for role, last in pairs({threatened = 5, mate = 5, bystander = 2, guard = 5, followed = 6}) do
                for _, temper in ipairs({"bold", "careful", "frightened"}) do
                    for _, cause in ipairs({"muzzle", "sights", "shot", "following"}) do
                        for number = 1, last do
                            step(npc, role, number, number - 1, temper, cause, 3)
                            pass(0.1)
                            check(not npc.goal, string.format("%s, step %d, %s, %s", role, number, temper, cause))
                        end
                        done(npc, last)
                    end
                end
            end
        end
        pass(10)
        step(trader, "threatened", 3, 2, "bold", "sights")
        pass(0.1)
        check(trader.state == "threat_na", "a bold trader draws")
        step(trader, "threatened", 3, 3, "bold", "shot")
        pass(0.1)
        check(trader.state == "hide_na", "a shot sends him behind the counter")
        step(trader, "threatened", 3, 3, "frightened", "sights")
        pass(0.1)
        check(trader.state == "hands_up", "a frightened one raises the hands")
        xr_meet.process_npc_usability(trader)
        check(not trader.talks, "no business with a weapon on him")
        done(trader, 3)
        xr_meet.process_npc_usability(trader)
        check(trader.talks, "and business again when it is off")
    )");
}

TEST(social_script, a_guard_comes_to_the_one_who_called)
{
    World world;
    world.run(R"(
        common_voice("voices\\one\\")
        local caller, guard = person(1), person(2, {place = at(0, 40)}, {section = "logic@base_guard"})
        pass(0.2)
        step(caller, "threatened", 4, 3, "frightened", "sights")
        step(guard, "guard", 1, 0, "bold", "called", 1)
        pass(0.1)
        check(guard.state == "rush" and math.abs(guard.goal.z - 8) < 0.1, "he runs to his side of the caller")
        guard.place = at(0, 12)
        pass(0.1)
        check(guard.state == "raid", "and walks the last metres ready")
        step(guard, "guard", 2, 1, "bold", "called", 1)
        pass(0.2)
        check(guard.state == "threat" and guard.warned == 1, "the first warning is his")
        local before = #caller.said
        step(caller, "threatened", 3, 4, "frightened", "sights")
        pass(1)
        check(#caller.said == before, "the caller leaves the words to him")
        step(guard, "guard", 3, 2, "bold", "called", 1)
        pass(3)
        check(guard.state == "threat_na" and guard.warned == 2, "the second warning belongs to a drawn weapon")
    )");
}

TEST(social_script, the_followed_speak_and_the_bold_shove_once)
{
    World world;
    world.run(R"(
        common_voice("voices\\one\\")
        local npc = person(1, {place = at(0, 1.5), gun = {}})
        pass(0.2)
        for number = 1, 3 do
            step(npc, "followed", number, number - 1, "bold", "following")
            check(not plays(npc), "he goes on with his way")
        end
        pass(0.2)
        check(npc.said[1] == [[voices\one\states\meet\meet_wait_]], "a word over the shoulder")
        step(npc, "followed", 4, 3, "bold", "following")
        pass(0.1)
        check(npc.state == "claim", "he stops and demands")
        pass(2.5)
        check(npc.state == "da_social_look", "and waits")
        step(npc, "followed", 5, 4, "bold", "following")
        pass(0.1)
        check(npc.state == "run" and math.abs(npc.goal.x) > 10, "he changes the way")
        step(npc, "followed", 6, 5, "bold", "following")
        check(npc.abused == 5.5 and not plays(npc), "the shove is the blow the game has")
        npc.abused = nil
        step(npc, "followed", 6, 6, "bold", "crowding")
        check(not npc.abused, "once")
        check(npc.warned == 0, "none of it is a warning")
    )");
}

TEST(social_script, a_warning_counts_when_it_was_said)
{
    World world;
    world.run(R"(
        recordings[ [[voices\one\threat\stop\stop_]] ] = 2
        recordings[ [[voices\one\threat\back_off\backoff_]] ] = 2
        recordings[ [[voices\one\talk\use\no_weapon_]] ] = 2
        local npc, custom = person(1), person(2, {voice = "voices\\one_custom\\"})
        local mute = person(3, {voice = "voices\\two\\"})
        pass(0.2)
        for _, one in ipairs({npc, custom, mute}) do step(one, "threatened", 2, 0, "bold", "sights") end
        pass(0.2)
        check(npc.warned == 1 and npc.said[1] == [[voices\one\threat\stop\stop_]], "the first path with recordings is taken")
        check(custom.warned == 1 and custom.said[1] == [[voices\one\threat\stop\stop_]], "from the common voice as well")
        check(custom.voice == "voices\\one_custom\\", "his own voice stays his")
        check(mute.warned == 0 and #mute.said == 0, "without recordings there is no warning")
        npc.sounding = false
        pass(3)
        check(npc.warned == 1, "the second warning waits for the drawn weapon")
        step(npc, "threatened", 3, 2, "bold", "sights")
        pass(0.2)
        check(npc.warned == 2 and npc.said[2] == [[voices\one\threat\back_off\backoff_]], "and comes with it")
        npc.sounding = false
        pass(20)
        check(npc.warned == 2, "there is no third one")

        local shot_at = person(4)
        pass(0.2)
        step(shot_at, "threatened", 3, 0, "bold", "shot")
        pass(0.2)
        check(shot_at.warned == 1, "after a shot the first warning comes with the weapon")
        pass(2)
        check(shot_at.warned == 1, "the second one after its pause")
        pass(1)
        check(shot_at.warned == 2, "and not later")

        local friend = person(5, {friend = true})
        pass(9)
        step(friend, "threatened", 2, 0, "careful", "sights")
        pass(0.2)
        check(friend.warned == 0 and friend.said[1] == [[voices\one\talk\use\no_weapon_]], "a friend only remarks on it")
        xr_meet.process_npc_usability(friend)
        check(not friend.talks, "and does not talk to him")
    )");
}

TEST(social_script, a_weapon_in_the_hands_is_remarked_on_by_those_who_watch)
{
    World world;
    world.run(R"(
        common_voice("voices\\one\\")
        local POSTURE, TOOL = social.POSTURE, social.TOOL
        local stranger = person(1, {place = at(0, 2)})
        local guard = person(2, {place = at(0, 6)}, {section = "logic@base_guard"})
        pass(0.2)
        social.on_player_posture(POSTURE.drawn, TOOL.firearm, 65535, POSTURE.away)
        pass(5)
        check(#guard.said == 0, "not at once")
        pass(2)
        check(#guard.said == 1 and guard.glance == 2 and guard.warned == 0, "the guard says it and it is no warning")
        check(captions[1] == [[voices\one\talk\use\no_weapon_1]], "with its subtitle")
        guard.sounding = false
        pass(50)
        check(#guard.said == 1 and #stranger.said == 0, "now and then only, and strangers say nothing")
        social.on_player_posture(POSTURE.away, TOOL.none, 65535, POSTURE.drawn)
        pass(200)
        check(#guard.said == 1, "a weapon put away is not spoken of")
    )");
}

TEST(social_script, a_meeting_that_answers_to_a_weapon_goes_first)
{
    World world;
    world.run(R"(
        local text = "[logic]\n[meet_own]\nclose_anim = {=actor_has_weapon} threat, wait\n[meet_plain]\nclose_anim = wait"
        local own = person(1, nil, {text = text, meet = "meet_own"})
        local plain = person(2, nil, {text = text, meet = "meet_plain"})
        local none = person(3, nil, {meet = "nil"})
        pass(0.2)
        for _, npc in ipairs({own, plain, none}) do
            step(npc, "threatened", 2, 0, "careful", "sights")
            check(plays(npc), "nobody meets the player yet")
            db.storage[npc:id()].meet.meet_manager.current_distance = "close"
        end
        check(not plays(own), "his own answer goes first")
        check(plays(plain) and plays(none), "the defaults are no answer of his own")
    )");
}

TEST(social_script, a_story_goes_on_where_it_was_broken_off)
{
    World world;
    world.run(R"(
        local seat = {scheme = "animpoint"}
        local teller, listener = person(1, nil, seat), person(2, nil, seat)
        person(3, nil, seat)
        pass(0.2)
        local camp = camp_of(100, 1, 2, 3)
        local manager = camp.sound_manager
        local function tell_story()
            end_phrase()
            camp.director, camp.active_state = 1, "story"
            camp:set_story()
            told_phrases = {}
            pass(0.1)
        end
        local function last() return told_phrases[#told_phrases] end

        tell_story()
        check(last() == "1:0", "it begins")
        end_phrase()
        pass(0.1)
        end_phrase()
        pass(0.1)
        check(last() == "1:2", "phrase after phrase")
        step(teller, "threatened", 2, 0, "careful", "sights")
        check(not manager.story and camp.active_state == "idle" and camp.sound_manager_started, "sights break it off")
        end_phrase()
        pass(8)
        check(last() == "1:2" and camp.active_state_time > clock, "no other story begins while he is aimed at")
        done(teller, 2)
        pass(5)
        check(last() == "1:2" and #told_phrases == 3, "nor before it is quiet")
        pass(2)
        check(#told_phrases == 4 and last() == "1:2" and camp.director == 1, "the broken phrase is said again")
        end_phrase()
        pass(0.1)
        check(last() == "3:3" and manager.story.name == "another story", "and the same story goes on")

        tell_story()
        end_phrase()
        step(listener, "threatened", 2, 0, "careful", "sights")
        done(listener, 2)
        pass(7)
        check(last() == "3:1", "broken in a pause it goes on with the next phrase")

        tell_story()
        end_phrase()
        pass(0.1)
        check(last() == "3:1", "the third one exclaims")
        camp:unregister_npc(3)
        check(manager.story and manager.story.next_phrase == 2 and camp.director == 1, "his leaving does not end the story")
        check(#manager.npc == 4, "both entries of him are gone")
        end_phrase()
        pass(0.1)
        check(last() == "1:2", "the teller goes on")

        camp:unregister_npc(1)
        check(camp.sound_manager_started and not manager.story, "a teller who leaves breaks it off and the circle talks on")
        end_phrase()
        pass(20)
        check(last() == "1:2" and #told_phrases == 3, "nobody else tells it")
        sit_down(camp, 1)
        pass(1)
        check(#told_phrases == 4 and last() == "1:2", "until he is back")

        camp:unregister_npc(1)
        end_phrase()
        pass(301)
        sit_down(camp, 1)
        pass(20)
        check(#told_phrases == 4, "after some minutes it is forgotten")

        tell_story()
        camp:unregister_npc(1)
        teller.dead = true
        end_phrase()
        sit_down(camp, 1)
        pass(20)
        check(#told_phrases == 1, "with the teller the story ends")

        local seated = person(4, nil, seat)
        person(5, nil, seat)
        local other = camp_of(101, 4, 5)
        pass(0.2)
        check(other.active_state_time <= clock, "a quiet circle may begin a story")
        step(seated, "threatened", 1, 0, "careful", "muzzle")
        pass(5)
        check(other.active_state_time > clock, "nobody begins one beside a man who is threatened")
    )");
}

TEST(social_script, a_teller_is_not_disturbed_by_a_player_near_by)
{
    World world;
    world.run(R"(
        local teller, listener = person(1), person(2)
        pass(0.2)
        local camp = camp_of(100, 1, 2)
        local function meets(npc)
            return xr_meet.evaluator_contact.evaluate({object = npc, a = db.storage[npc:id()].meet}) == "met"
        end
        check(meets(teller) and meets(listener), "in idle talk everybody greets")
        camp.director, camp.active_state = 1, "story"
        check(not meets(teller) and meets(listener), "the teller goes on with his story")
        db.storage[1].victim_surrender = 0
        check(meets(teller), "but gives up to the player")
    )");
}

TEST(social_script, a_trader_behind_bars_is_angry_while_he_is_aimed_at)
{
    World world;
    world.run(R"(
        local POSTURE, TOOL = social.POSTURE, social.TOOL
        local npc = object(1, {trader = true, place = at(0, 3)})
        local trader = setmetatable({object = npc, st = {}}, mob_trader.mob_trader)
        trader:reset_scheme()
        clock = 60000
        social.on_player_posture(POSTURE.drawn, TOOL.firearm, 65535, POSTURE.away)
        check(npc.talks and npc.motion == "idle", "a weapon in the hands does not disturb him")
        social.on_player_posture(POSTURE.sights, TOOL.firearm, 1, POSTURE.drawn)
        check(not npc.talks and npc.motion == "talk_angry_0" and #npc.said == 1, "sights do")
        trader:on_global_anim_request()
        check(npc.motion == "wonder", "his motions are angry ones")
        trader:on_head_anim_request()
        check(npc.head ~= "talk_0", "and those of the head")
        pass(5)
        check(#npc.said == 1, "he does not chatter")
        pass(8)
        check(#npc.said == 2, "but says it again")
        social.on_player_posture(POSTURE.drawn, TOOL.firearm, 65535, POSTURE.sights)
        check(npc.talks and npc.motion == "idle", "he serves as soon as they are off him")

        social.on_player_posture(POSTURE.sights, TOOL.grenade, 65535, POSTURE.drawn)
        check(not npc.talks, "a grenade in the hand is as bad")
        db.actor.place = at(0, 60)
        pass(1)
        check(npc.talks, "from near")
    )");
}

// The motions and the words of anger are those of one model: another trader only closes the talk.
TEST(social_script, a_trader_of_another_model_only_closes_the_talk)
{
    World world;
    world.run(R"(
        local POSTURE, TOOL = social.POSTURE, social.TOOL
        local npc = object(1, {trader = true, place = at(0, 3), motions = {idle = true, talk_0 = true}})
        local trader = setmetatable({object = npc, st = {}}, mob_trader.mob_trader)
        trader:reset_scheme()
        clock = 60000
        social.on_player_posture(POSTURE.sights, TOOL.firearm, 1, POSTURE.away)
        check(not npc.talks and npc.motion == "idle", "he stands as he stood")
        trader:on_global_anim_request()
        trader:on_head_anim_request()
        pass(20)
        check(npc.motion == "idle" and npc.head == "talk_0" and #npc.said == 0, "and says nothing")
        social.on_player_posture(POSTURE.drawn, TOOL.firearm, 65535, POSTURE.sights)
        check(npc.talks, "he serves again")
    )");
}

// A meeting that opens the talk only when its answer changes has it back after a refusal, and one that is closed stays so.
TEST(social_script, a_talk_is_open_again_after_a_refusal)
{
    World world;
    world.run(R"(
        local open, closed = person(1), person(2)
        pass(0.2)
        closed.talks = false
        for _, npc in ipairs({open, closed}) do
            local manager = db.storage[npc:id()].meet.meet_manager
            manager.use = npc == open and "self" or "false"
            step(npc, "threatened", 3, 0, "careful", "sights")
            npc.talking, npc.settled = npc == open, true
        end
        xr_meet.process_npc_usability(open)
        xr_meet.process_npc_usability(closed)
        check(not open.talks and not open.talking, "the talk is cut off")
        done(open, 3)
        done(closed, 3)
        pass(10)
        local manager = db.storage[1].meet.meet_manager
        xr_meet.process_npc_usability(open)
        xr_meet.process_npc_usability(closed)
        check(open.talks and manager.use == nil, "open again, and the meeting decides anew")
        check(not closed.talks, "who does not talk still does not")
    )");
}

TEST(social_script, a_mod_may_leave_a_person_alone_for_a_while)
{
    World world;
    world.run(R"(
        local npc = person(1)
        pass(0.2)
        check(npc.told.kind == social.PERSON.ordinary, "one of the people")
        social.leave_alone(npc)
        check(npc.told.kind == social.PERSON.none, "none of them")
        social.leave_alone(npc, false)
        check(npc.told.kind == social.PERSON.ordinary, "again one of them")
    )");
}

TEST(social_script, the_player_is_no_danger_on_a_ladder_and_people_come_back_one_by_one)
{
    World world;
    world.run(R"(
        local npc, other = person(1), person(2)
        pass(0.2)
        local function in_danger(who) return xr_danger.evaluator_danger.evaluate({object = who}) end
        npc.danger = danger_of(db.actor)
        check(in_danger(npc), "without a ladder it is a danger")
        step(npc, "threatened", 2, 0, "careful", "shot")
        check(not in_danger(npc) and not db.storage[1].danger_flag, "on the ladder it is not")
        npc.danger = danger_of(db.actor, danger_object.grenade)
        check(in_danger(npc), "but a grenade in the air is")
        npc.danger = danger_of(db.actor)
        step(npc, "threatened", 5, 2, "bold", "shot")
        check(in_danger(npc), "in the fight it is again")
        done(npc, 5)
        pass(10)

        npc.danger = danger_of(other)
        check(in_danger(npc) and not plays(npc), "he is in danger")
        npc.danger = nil
        check(not in_danger(npc) and plays(npc), "when it is over he stands ready")
        pass(0.1)
        check(npc.state == "guard", "with the weapon")
        pass(9)
        check(npc.state == "da_social_look" and not plays(npc), "then he looks round and goes back")
    )");
}

TEST(social_script, switched_off_it_leaves_the_base_scripts_alone)
{
    World world;
    world.run(R"(
        common_voice("voices\\one\\")
        local npc, listener = person(1), person(2)
        pass(0.2)
        step(npc, "threatened", 3, 0, "frightened", "sights")
        check(plays(npc), "it is on")
        features.social = false
        check(not plays(npc), "the body is given back at once")
        xr_meet.process_npc_usability(npc)
        check(npc.talks, "he talks")
        npc.danger = {object = function() return db.actor end}
        check(xr_danger.evaluator_danger.evaluate({object = npc}), "the player is a danger")

        local camp = camp_of(100, 1, 2)
        camp.director, camp.active_state = 1, "story"
        camp:set_story()
        check(xr_meet.evaluator_contact.evaluate({object = npc, a = {}}) == "met", "a teller greets")
        camp:unregister_npc(1)
        check(camp.sound_manager_started == false and #camp.sound_manager.npc == 3, "a circle is left as the game leaves it")

        local trader = setmetatable({object = object(3, {trader = true}), st = {}}, mob_trader.mob_trader)
        trader:reset_scheme()
        social.on_player_posture(social.POSTURE.sights, social.TOOL.firearm, 3, social.POSTURE.away)
        check(trader.object.talks, "and a trader serves")
        pass(1)
        features.social = true
        check(not plays(npc), "nobody is taken up in the middle when it is on again")
    )");
}

TEST(social_script, the_planner_knows_the_place_of_the_scheme)
{
    World world;
    world.run(R"(
        local manager = person(1).manager
        local property = stalker_ids.da_property_social
        for _, id in ipairs({xr_actions_id.alife, xr_actions_id.stohe_meet_base + 1, xr_actions_id.state_mgr + 2,
            xr_actions_id.corpse_exist, xr_actions_id.wounded_exist}) do
            check(manager.actions[id].needs[property] == false, "it waits for the scheme")
        end
        local needs = manager.actions[stalker_ids.da_action_social].needs
        check(needs[stalker_ids.property_alive] and needs[property], "the living, when there is something to play")
        for _, name in ipairs({"property_enemy", "property_danger", "property_anomaly"}) do
            check(needs[stalker_ids[name]] == false, name .. " goes first")
        end
        check(schemes.da_social == "dead_air_x64_ai_social", "the scheme is known by its file")
        check(state_mgr.no_idle_alife_ids[stalker_ids.da_action_social], "and keeps the idle motions out")
        for _, name in ipairs({"da_social_look", "da_social_walk", "da_social_back", "da_social_start"}) do
            local state = state_lib.states[name]
            check(state and state.movement and state.mental and state.bodystate, name)
        end
        callbacks = {}
        social.on_game_start()
        check(next(callbacks) == nil, "a second start does nothing")
    )");
}

TEST(social_script, every_phrase_has_well_formed_paths)
{
    World world;
    world.run(R"(
        local ini, rows = system_ini(), 0
        for index = 0, ini:line_count("ai_social_voice") - 1 do
            local _, group, paths = ini:r_line("ai_social_voice", index)
            rows = rows + 1
            check(paths ~= "", group .. " has a path")
            for path in string.gmatch(paths, "[^,%s]+") do
                check(string.match(path, "^[%l_\\]+_$") and not string.find(path, "\\\\", 1, true), group .. ": " .. path)
            end
        end
        local groups = {"turn_away", "first", "second", "leave", "fear", "wait", "demand", "insult", "after"}
        check(rows == #groups, "no word nobody says")
        for _, group in ipairs(groups) do check(ini:line_exist("ai_social_voice", group), group) end
    )");
}
