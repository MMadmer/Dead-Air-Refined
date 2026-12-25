// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The description of a smart cover is a table of a script, a mod's among them: what is wrong in it is named in the log and left
// out, and the rest of the cover stands.
#include "xrGame/StdAfx.h"

#include "xrGame/creature/smart_cover_description.h"
#include "xrGame/creature/smart_cover_loophole.h"
#include "xrGame/creature/smart_cover_transition.hpp"
#include "xrScriptEngine/script_engine.hpp"
#include "xrScriptEngine/script_space.hpp"

#include "check.h"

#include <algorithm>
#include <string>
#include <vector>

namespace
{
std::vector<std::string> g_cover_log;

constexpr pcstr cover_descriptions = R"(
local function loophole(id)
    return {
        id = id,
        fov_position = at(1, 0, 0), fov_direction = at(0, 0, 2), enter_direction = at(1, 0, 0),
        danger_fov_direction = at(0, 0, 1), fov = 90, danger_fov = 90, range = 20,
        actions = { idle = { animations = { idle = { 'stand', 7, 'sit' }, empty = {}, no_list = 'stand' } } },
        transitions = {
            { action_from = 'idle', action_to = 'fire', weight = 1, animations = { 'rise' } },
            { action_from = 'fire', action_to = 'idle', weight = 1 },
        },
    }
end

local function placeless(id)
    local result = loophole(id)
    result.fov_position = nil
    return result
end

local function wordy(id)
    local result = loophole(id)
    result.fov_direction = 'forward'
    return result
end

local walk = { precondition_functor = 'covers.always', actions = { { position = at(0, 0, 1), body_state = 1 } } }
local bodiless = { precondition_functor = 'covers.always', actions = { { position = at(0, 0, 1), body_state = 9 } } }

smart_covers = { descriptions = {
    half_right = {
        loopholes = { loophole('first'), 'a word', placeless('nowhere'), loophole('first'), wordy('worded'), loophole('second') },
        transitions = {
            { vertex0 = '', vertex1 = 'first', weight = 1, actions = { 5, walk } },
            5,
            { vertex0 = 'first', vertex1 = 'nowhere', weight = 1, actions = { walk } },
            { vertex0 = 'first', vertex1 = 'second', actions = { walk } },
            { vertex0 = 'second', vertex1 = '', weight = 1, actions = { bodiless, {} } },
        },
    },
    empty = {},
} }
)";

struct CoverScripts
{
    LogCallback before;

    CoverScripts()
    {
        tests::start_file_system();
        tests::set_settings("[none]\n");
        GEnv.ScriptEngine = xr_new<CScriptEngine>();
        GEnv.ScriptEngine->init(&register_vector, false);
        lua_State* L = GEnv.ScriptEngine->lua();
        const bool loaded = luaL_dostring(L, cover_descriptions) == 0;
        CHECK(loaded, "%s", loaded ? "" : lua_tostring(L, -1));
        g_cover_log.clear();
        before = SetLogCB({[](void*, pcstr line) { g_cover_log.emplace_back(line); }, nullptr});
    }

    ~CoverScripts()
    {
        SetLogCB(before);
        xr_delete(GEnv.ScriptEngine);
    }

    static void register_vector(lua_State* L)
    {
        using namespace luabind;
        module(L)
        [
            class_<Fvector>("vector"),
            def("at", +[](float x, float y, float z) { return Fvector().set(x, y, z); })
        ];
    }
};

bool cover_log_names(pcstr place, pcstr what)
{
    return std::ranges::any_of(g_cover_log, [&](const std::string& line)
        { return line.find(place) != line.npos && line.find(what) != line.npos; });
}
} // namespace

TEST(smart_cover, what_is_wrong_is_left_out_and_named)
{
    const CoverScripts scripts;
    const smart_cover::description cover("half_right");

    CHECK(cover.loopholes().size() == 2, "%d", int(cover.loopholes().size()));
    CHECK(!cover.get_loophole("nowhere") && !cover.get_loophole("worded"));
    CHECK(cover_log_names("smart_covers.descriptions.half_right.loopholes[2]", "table"));
    CHECK(cover_log_names("smart_covers.descriptions.half_right.loopholes[3]", "fov_position"));
    CHECK(cover_log_names("smart_covers.descriptions.half_right.loopholes[4]", "left out"));
    CHECK(cover_log_names("smart_covers.descriptions.half_right.loopholes[5]", "fov_direction"));

    const smart_cover::loophole* const first = cover.get_loophole("first");
    const smart_cover::loophole* const second = cover.get_loophole("second");
    if (!first || !second)
        return;
    CHECK(first->usable() && first->enterable() && !first->exitable());
    CHECK(second->usable() && !second->enterable() && second->exitable());
    CHECK_NEAR(first->fov_direction().z, 1.f, 0.0001f);

    const auto* const idle = first->action_animations("idle", "idle");
    CHECK(idle && idle->size() == 2 && (*idle)[0] == "stand" && (*idle)[1] == "sit");
    CHECK(!first->action_animations("idle", "empty") && !first->action_animations("idle", "no_list"));
    CHECK(!first->action_animations("idle", "shoot") && !first->action_animations("fire", "idle"));
    CHECK(first->transition_animations("idle", "fire") && !first->transition_animations("fire", "idle"));

    const auto edge = [&](pcstr from, pcstr to)
    { return cover.transitions().edge(smart_cover::transform_vertex(from, true), smart_cover::transform_vertex(to, false)); };
    CHECK(edge("", "first") && edge("", "first")->data().size() == 1);
    CHECK(!edge("first", "nowhere") && !edge("first", "second"));
    CHECK(edge("second", "") && edge("second", "")->data().empty(), "a way without an action is walked");
}

TEST(smart_cover, a_description_that_is_not_there_is_an_empty_cover)
{
    const CoverScripts scripts;
    const smart_cover::description unknown("unknown"), empty("empty");
    CHECK(unknown.loopholes().empty() && empty.loopholes().empty());
    CHECK(!unknown.get_loophole("first") && !unknown.get_loophole(""));
    CHECK(cover_log_names("smart_covers.descriptions.unknown", "no smart cover"));
    CHECK(cover_log_names("smart_covers.descriptions.empty", "loopholes"));
}
