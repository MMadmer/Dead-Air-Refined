// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"
#include "object/object_item_over.h"

#include "alife/xrServer_Object_Base.h"

#include <typeinfo>

using ServerObject = ObjectFactory::ServerObjectBaseClass;

namespace
{
// A constructor that fails says so and makes nothing.
constexpr pcstr guarded = R"lua(
local class, say = ...
return function(section)
    local ok, object = pcall(class, section)
    if ok then return object end
    say(section, tostring(object))
end
)lua";
} // namespace

CObjectItemOver::CObjectItemOver(
    const CObjectItemAbstract& below, const pcstr name, const pcstr script, const pcstr module)
    : CObjectItemAbstract(below.clsid(), name), m_below(below), m_script(script), m_module(module)
{
}

void CObjectItemOver::say(const pcstr section, const pcstr why) const
{
    if (!std::exchange(m_said, true))
        Msg("! XMS: module [%s] [classes] %s: [%s] is made without it - %s: %s", m_module.c_str(), m_script_clsid.c_str(),
            section, m_script.c_str(), why);
}

int CObjectItemOver::say_for_lua(lua_State* const state)
{
    const auto* const self = static_cast<const CObjectItemOver*>(lua_touserdata(state, lua_upvalueindex(1)));
    self->say(luaL_checkstring(state, 1), luaL_checkstring(state, 2));
    return 0;
}

bool CObjectItemOver::find() const
{
    luabind::object found;
    if (!GEnv.ScriptEngine->function_object(m_script.c_str(), found, LUA_TUSERDATA))
        return false;

    lua_State* const L = GEnv.ScriptEngine->lua();
    const int top = lua_gettop(L);
    bool made = !luaL_loadbuffer(L, guarded, xr_strlen(guarded), "@xms.classes");
    if (made)
    {
        found.push(L);
        lua_pushlightuserdata(L, const_cast<CObjectItemOver*>(this));
        lua_pushcclosure(L, &CObjectItemOver::say_for_lua, 1);
        made = !lua_pcall(L, 2, 1, 0);
    }
    if (made)
        m_creator = luabind::object(luabind::from_stack(L, -1));
    lua_settop(L, top);
    return made;
}

// Null when the script fails.
ServerObject* CObjectItemOver::make(const pcstr section) const
{
    if (m_is == Is::New)
    {
        m_is = find() ? Is::Untried : Is::Unfit;
        if (m_is == Is::Unfit)
            say(section, "there is no such class");
    }
    if (m_is == Is::Unfit)
        return nullptr;

    try
    {
        const auto found = luabind::call_function<luabind::object>(m_creator, section);
        ServerObject* const made = luabind::type(found) == LUA_TUSERDATA ?
            luabind::object_cast<ServerObject*>(found, luabind::policy_list<luabind::policy::adopt<0>>()) :
            nullptr;
        if (ServerObject* const object = made ? made->init() : nullptr)
            return object;
        say(section, "it makes no server object");
    }
    catch (const std::exception& error)
    {
        say(section, error.what());
    }
    catch (...)
    {
        say(section, "it fails");
    }
    return nullptr;
}

ServerObject* CObjectItemOver::server_object(const LPCSTR section) const
{
    ServerObject* own = make(section);
    if (!own)
        return m_below.server_object(section);
    if (m_is == Is::Good)
        return own;

    // The object on the level reads what its server object has written, so both are of one class of the engine: that of the
    // script class below, whichever of the scripts stand between.
    ServerObject* below = m_below.server_object(section);
    if (!below || typeid(*below) == typeid(*own))
    {
        m_is = Is::Good;
        F_entity_Destroy(below);
        return own;
    }
    m_is = Is::Unfit;
    say(section, "it is derived from another class of the engine than the one the game has there");
    F_entity_Destroy(own);
    return below;
}
