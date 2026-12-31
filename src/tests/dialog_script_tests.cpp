// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The talk about work, anomalies, news and tips every NPC is ready for (dialog_manager.script), built and asked the way the
// engine does it, over a small world of Lua.
#include "xrCore/stdafx.h"

#include "check.h"

#include <lua.hpp>

namespace
{
// What the script takes from the engine and from its neighbours, and a dialog that keeps what it is given.
constexpr const char* engine_part = R"lua(
    function printf(...) error(string.format(...)) end
    function character_community(who) return who.community end
    function has_alife_info() return false end
    level = {name = function() return "l01_escape" end}
    xr_wounded = {is_wounded = function() return false end}
    db = {actor = {community = "actor_stalker"}}
    local function named(path)
        local found = _G
        for part in string.gmatch(path, "[^%.]+") do found = found and found[part] end
        return found
    end
    alun_utils = {findfunction = function(path) return named(path) end}

    dialog_manager = setmetatable({}, {__index = _G})
    setfenv(assert(loadfile((...))), dialog_manager)()

    function person(id, community) return {community = community, id = function() return id end} end

    function new_talk()
        local talk = {phrases = {}, after = {}}
        function talk:AddPhrase(text, id, previous)
            check(not self.phrases[id], text .. " has an ID of its own")
            local phrase = {text = text, id = id, needs = {}, does = {}}
            function phrase:GetPhraseScript() return self end
            function phrase:AddPrecondition(name) table.insert(self.needs, name) end
            function phrase:AddAction(name) table.insert(self.does, name) end
            function phrase:SetScriptText() end
            self.phrases[id] = phrase
            self.after[previous] = self.after[previous] or {}
            table.insert(self.after[previous], phrase)
            return phrase
        end
        dialog_manager.init_new_dialog(talk)
        return talk
    end

    -- The actor asks of a subject: what the NPC may answer.
    function ask(talk, npc, subject)
        local asked
        for _, phrase in ipairs(talk.after["1"]) do
            if string.find(phrase.text, "^dm_" .. subject .. "_general_") then asked = phrase end
        end
        for _, name in ipairs(asked.does) do named(name)(db.actor, npc, "talk", asked.id) end
        local answers = {}
        for _, phrase in ipairs(talk.after[asked.id]) do
            local fits = true
            for _, name in ipairs(phrase.needs) do
                fits = fits and named(name)(npc, db.actor, "talk", asked.id, phrase.id)
            end
            if fits then table.insert(answers, phrase) end
        end
        return answers
    end
    function say(npc, phrase)
        for _, name in ipairs(phrase.does) do named(name)(npc, db.actor, "talk", phrase.id) end
    end
    function is_one(answers, text) return #answers == 1 and string.find(answers[1].text, text) ~= nil end

    function known(subject, id, community)
        dialog_manager.phrase_table[subject][id] = {id = id, name = "dm_" .. subject .. "_of_" .. community,
            npc_community = {community}, actor_community = "not_set", level = "not_set", info = {}, once = "true",
            wounded = "false", smart = ""}
    end
    known("job", "1001", "bandit")
    known("tips", "1002", "all")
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
        run(engine_part, GRIZZLY_TESTS_FOLDER
            "/../../packaging/dead-air-x64/compatibility/gamedata/scripts/dialog_manager.script");
    }
    ~World() { lua_close(state); }

    void run(const char* chunk, const char* argument = "")
    {
        lua_settop(state, 0);
        int status = luaL_loadstring(state, chunk);
        if (!status)
        {
            lua_pushstring(state, argument);
            status = lua_pcall(state, 1, 0, 0);
        }
        const char* const text = status ? lua_tostring(state, -1) : nullptr;
        CHECK(!status, "%s", text ? text : "an error that is no text");
    }
};
} // namespace

TEST(dialog_script, every_phrase_has_an_id_of_its_own)
{
    World world;
    world.run("new_talk() new_talk()");
}

TEST(dialog_script, who_knows_nothing_of_a_subject_says_so)
{
    World world;
    world.run(R"(
        local talk, stalker = new_talk(), person(5, "stalker")
        for _, subject in ipairs({"job", "anomalies", "information"}) do
            check(is_one(ask(talk, stalker, subject), "^dm_do_not_know_"), subject .. ": he does not know")
        end
        check(is_one(ask(talk, person(6, "bandit"), "job"), "^dm_job_of_bandit$"), "a bandit does")
    )");
}

TEST(dialog_script, what_is_told_is_told_once)
{
    World world;
    world.run(R"(
        local talk, stalker = new_talk(), person(5, "stalker")
        local answers = ask(talk, stalker, "tips")
        check(is_one(answers, "^dm_tips_of_all$"), "he has a tip")
        say(stalker, answers[1])
        check(is_one(ask(talk, stalker, "tips"), "^dm_no_more_"), "and no other")
        check(is_one(ask(talk, person(6, "bandit"), "tips"), "^dm_tips_of_all$"), "another has not told it yet")
    )");
}
