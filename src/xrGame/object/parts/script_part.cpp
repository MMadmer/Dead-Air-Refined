// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"
#include "object/parts/script_part.h"

#include "base/Hit.h"
#include "object/GameObject.h"
#include "object/script_game_object.h"
#include "object/script_hit.h"
#include "xrCore/Tuning.h"
#include "xrEngine/device.h"

#include <thread>

namespace Parts
{
namespace
{
constexpr size_t most_tables = 16;

// configs\engine\objects.ltx
struct ScriptedObjects
{
    u32 asks_again;

    void Read(const Tuning::Section& in) { in(asks_again, "asks_again"); }
};
const Tuning::Table<ScriptedObjects> g_scripted_objects{"engine_objects_scripts"};

lua_State* s_state = nullptr;
int s_dispatcher = LUA_NOREF;
std::thread::id s_thread;
bool s_failed = false;
xr_vector<shared_str> s_said; // the sections with a fault

bool at_hand()
{
    return s_state && GEnv.ScriptEngine && GEnv.ScriptEngine->lua() == s_state && std::this_thread::get_id() == s_thread;
}

// At hand alone.
template <typename... Args>
u32 tell(const pcstr moment, const CGameObject& object, Args... args)
{
    try
    {
        lua_rawgeti(s_state, LUA_REGISTRYINDEX, s_dispatcher);
        const luabind::object dispatcher(luabind::from_stack(s_state, -1));
        lua_pop(s_state, 1);
        return u32(luabind::call_function<int>(dispatcher, moment, int(object.ID()), std::move(args)...));
    }
    catch (const std::exception& error)
    {
        if (!std::exchange(s_failed, true))
            Msg("! [MODS] the scripts of [%s], %s: %s", object.cNameSect().c_str(), moment, error.what());
    }
    return 0;
}

bool is_identifier(const std::string_view word)
{
    const auto letter = [](const char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; };
    return !word.empty() && letter(word.front()) &&
        std::ranges::all_of(word, [&](const char c) { return letter(c) || (c >= '0' && c <= '9'); });
}
} // namespace

xr_vector<xr_string> script_tables(const pcstr list, xr_vector<xr_string>& strange)
{
    xr_vector<xr_string> tables;
    for (int i = 0, count = _GetItemCount(list); i < count; ++i)
    {
        string256 item;
        const xr_string name = _GetItem(list, i, item);
        if (name.empty())
            continue;
        const std::string_view word(name.c_str(), name.size());
        const size_t dot = word.find('.');
        if (dot == word.npos || !is_identifier(word.substr(0, dot)) || !is_identifier(word.substr(dot + 1)) ||
            tables.size() == most_tables)
            strange.push_back(name);
        else if (std::ranges::find(tables, name) == tables.end())
            tables.push_back(name);
    }
    return tables;
}

void Script::Enter(lua_State* const state, const int dispatcher)
{
    s_state = state;
    s_dispatcher = dispatcher;
    s_thread = std::this_thread::get_id();
    s_failed = false;
    s_said.clear();
}

void Script::load(const pcstr section)
{
    xr_vector<xr_string> strange;
    xr_string all;
    for (const xr_string& name : script_tables(pSettings->read_if_exists<pcstr>(section, "part_scripts", ""), strange))
        (all += all.empty() ? "" : " ") += name;
    m_tables = all.c_str();

    if ((!strange.empty() || all.empty()) && std::ranges::find(s_said, shared_str(section)) == s_said.end())
    {
        s_said.emplace_back(section);
        if (strange.empty())
            Msg("! [%s] object_parts: the part 'script' needs part_scripts", section);
        else
            Msg("! [%s] part_scripts: '%s' is left out: up to %zu names <script>.<table> are meant", section,
                strange.front().c_str(), most_tables);
    }
}

void Script::spawned()
{
    if (!m_tables.size() || !at_hand())
        return;
    m_there = true;
    m_moments =
        tell("spawned", object(), object().lua_game_object(), object().cNameSect().c_str(), m_tables.c_str());
}

void Script::leaving()
{
    m_moments = 0;
    m_free = true;
    if (std::exchange(m_there, false) && at_hand())
        (void)tell("leaving", object());
}

void Script::think(const u32 dt)
{
    if (m_moments & Thinks && at_hand())
        m_moments = tell("think", object(), int(dt));
}

void Script::hit(SHit& hit)
{
    if (!(m_moments & MindsHits) || !at_hand())
        return;
    // Lua has a copy of its own, which a script may keep.
    CScriptHit own(hit, CGameObject::lua_game_object(hit.who));
    const luabind::object shown(s_state, own);
    m_moments = tell("hit", object(), shown, int(hit.boneID));

    CScriptHit* const none = nullptr;
    const CScriptHit* const changed = luabind::object_cast_nothrow<CScriptHit*>(shown, none);
    const pcstr wrong = changed ? changed->change(hit) : nullptr;
    if (wrong && std::ranges::find(s_said, object().cNameSect()) == s_said.end())
    {
        s_said.push_back(object().cNameSect());
        Msg("! [MODS] the scripts of [%s], hit: its %s is no number a hit may have and stays as it was",
            object().cNameSect().c_str(), wrong);
    }
}

bool Script::can_be_taken() const
{
    if (at_hand() && m_moments & MindsTaking && Device.dwTimeGlobal >= m_ask_again)
    {
        m_ask_again = Device.dwTimeGlobal + g_scripted_objects->asks_again;
        const u32 answer = tell("can_be_taken", object());
        m_moments = answer & ~u32(Refuses);
        m_free = !(answer & Refuses);
    }
    return m_free;
}
} // namespace Parts
