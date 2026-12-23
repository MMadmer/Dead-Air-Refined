////////////////////////////////////////////////////////////////////////////
//	Module 		: script_binder.cpp
//	Created 	: 26.03.2004
//  Modified 	: 26.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Script objects binder
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "ai_space.h"
#include "xrScriptEngine/script_engine.hpp"
#include "script_binder.h"
#include "xrServer_Objects_ALife.h"
#include "script_binder_object.h"
#include "script_game_object.h"
#include "GameObject.h"
#include "Level.h"

CScriptBinder::CScriptBinder(CGameObject* owner) : owner(owner) {}

CScriptBinder::~CScriptBinder() { VERIFY(!m_object); }

void CScriptBinder::clear()
{
    try
    {
        xr_delete(m_object);
    }
    catch (...)
    {
        m_object = nullptr;
    }
}

// A script that failed is taken off its object for good, so the log says whose it was and why.
template <typename Call>
bool CScriptBinder::Guarded(pcstr what, Call&& call)
{
    pcstr reason = "unknown exception";
    try
    {
        call();
        return true;
    }
    catch (const std::exception& error)
    {
        reason = error.what();
        Msg("! [%s] loses its script binder: %s failed: %s", owner->cName().c_str(), what, reason);
    }
    catch (...)
    {
        Msg("! [%s] loses its script binder: %s failed: %s", owner->cName().c_str(), what, reason);
    }
    clear();
    return false;
}

void CScriptBinder::reinit()
{
    if (m_object)
        Guarded("reinit", [&] { m_object->reinit(); });
}

void CScriptBinder::reload(LPCSTR section)
{
    VERIFY(!m_object);
    if (!pSettings->line_exist(section, "script_binding"))
        return;

    luabind::functor<void> lua_function;
    if (!GEnv.ScriptEngine->functor(pSettings->r_string(section, "script_binding"), lua_function))
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "function %s is not loaded!", pSettings->r_string(section, "script_binding"));
        return;
    }

    if (Guarded("script_binding", [&] { lua_function(owner->lua_game_object()); }) && m_object)
        Guarded("reload", [&] { m_object->reload(section); });
}

BOOL CScriptBinder::net_Spawn(CSE_Abstract* DC)
{
    BOOL result = TRUE;
    CSE_ALifeObject* object = smart_cast<CSE_ALifeObject*>(DC);
    if (object && m_object)
        Guarded("net_spawn", [&] { result = m_object->net_Spawn(object); });
    return result;
}

void CScriptBinder::net_Destroy()
{
    if (m_object)
        Guarded("net_destroy", [&] { m_object->net_Destroy(); });
    xr_delete(m_object);
}

void CScriptBinder::set_object(CScriptBinderObject* object)
{
    VERIFY2(!m_object, "Cannot bind to the object twice!");
    m_object = object;
    Level().Objects.o_listen(owner->ID());
}

void CScriptBinder::shedule_Update(u32 time_delta)
{
    if (m_object)
        Guarded("update", [&] { m_object->shedule_Update(time_delta); });
}

void CScriptBinder::save(NET_Packet& output_packet)
{
    if (m_object)
        Guarded("save", [&] { m_object->save(&output_packet); });
}

void CScriptBinder::load(IReader& input_packet)
{
    if (m_object)
        Guarded("load", [&] { m_object->load(&input_packet); });
}

BOOL CScriptBinder::net_SaveRelevant()
{
    BOOL result = FALSE;
    if (m_object)
        Guarded("net_save_relevant", [&] { result = m_object->net_SaveRelevant(); });
    return result;
}

void CScriptBinder::net_Relcase(IGameObject* object)
{
    if (m_object)
        Guarded("net_Relcase", [&] { m_object->net_Relcase(object->lua_game_object()); });
}

bool CScriptBinder::hears_farewells()
{
    bool hears = false;
    if (m_object)
        Guarded("net_Relcase", [&] { hears = m_object->hears_farewells(); });
    return hears;
}
