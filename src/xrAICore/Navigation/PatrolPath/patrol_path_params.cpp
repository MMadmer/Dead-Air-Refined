////////////////////////////////////////////////////////////////////////////
//	Module 		: patrol_path_params.cpp
//	Created 	: 30.09.2003
//  Modified 	: 29.06.2004
//	Author		: Dmitriy Iassenev
//	Description : Patrol path parameters class
////////////////////////////////////////////////////////////////////////////

#include "pch.hpp"

#include "patrol_path_params.h"
#include "patrol_path_storage.h"
#include "AISpaceBase.hpp"
#include "Include/xrAPI/xrAPI.h"

#include "xrScriptEngine/script_engine.hpp"

CPatrolPathParams::CPatrolPathParams(LPCSTR caPatrolPathToGo, EPatrolStartType tPatrolPathStart,
    EPatrolRouteType tPatrolPathStop, bool bRandom, u32 index)
    : m_path_name(caPatrolPathToGo)
{
    m_path = GEnv.AISpace->patrol_paths().path(m_path_name, true);

    THROW3(m_path, "There is no patrol path", caPatrolPathToGo);

    m_tPatrolPathStart = tPatrolPathStart;
    m_tPatrolPathStop = tPatrolPathStop;
    m_bRandom = bRandom;
    m_previous_index = index;
}

CPatrolPathParams::~CPatrolPathParams() {}
u32 CPatrolPathParams::count() const
{
    VERIFY(m_path);
    return u32(m_path->vertices().size());
}

const Fvector& CPatrolPathParams::point(u32 index) const
{
    VERIFY(m_path);
    VERIFY(!m_path->vertices().empty());
    if (!m_path->vertex(index))
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
            "Can't get information about patrol point number %d in the patrol way %s", index, m_path_name.c_str());
        index = (*m_path->vertices().begin()).second->vertex_id();
    }
    VERIFY(m_path->vertex(index));
    return (m_path->vertex(index)->data().position());
}

u32 CPatrolPathParams::level_vertex_id(u32 index) const
{
    const CPatrolPath::CVertex* vertex = m_path ? m_path->vertex(index) : nullptr;
    if (!vertex)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
            "Can't get level vertex id for patrol point number %d in the patrol way %s", index, m_path_name.c_str());
        return (u32(-1));
    }
    return (vertex->data().level_vertex_id());
}

GameGraph::_GRAPH_ID CPatrolPathParams::game_vertex_id(u32 index) const
{
    const CPatrolPath::CVertex* vertex = m_path ? m_path->vertex(index) : nullptr;
    if (!vertex)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
            "Can't get game vertex id for patrol point number %d in the patrol way %s", index, m_path_name.c_str());
        return (GameGraph::_GRAPH_ID(-1));
    }
    return (vertex->data().game_vertex_id());
}

u32 CPatrolPathParams::point(LPCSTR name) const
{
    if (m_path->point(name))
        return (m_path->point(name)->vertex_id());
    return (u32(-1));
}

// No point matches the position on an empty path: answer like the name overload above does
u32 CPatrolPathParams::point(const Fvector& point) const
{
    if (const CPatrolPath::CVertex* vertex = m_path ? m_path->point(point) : nullptr)
        return (vertex->vertex_id());
    return (u32(-1));
}

bool CPatrolPathParams::flag(u32 index, u8 flag_index) const
{
    const CPatrolPath::CVertex* vertex = m_path ? m_path->vertex(index) : nullptr;
    if (!vertex)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
            "Can't get flag of patrol point number %d in the patrol way %s", index, m_path_name.c_str());
        return (false);
    }
    return (!!(vertex->data().flags() & (u32(1) << flag_index)));
}

Flags32 CPatrolPathParams::flags(u32 index) const
{
    const CPatrolPath::CVertex* vertex = m_path ? m_path->vertex(index) : nullptr;
    if (!vertex)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
            "Can't get flags for patrol point number %d in the patrol way %s", index, m_path_name.c_str());
        return {};
    }
    return Flags32().assign(vertex->data().flags());
}

LPCSTR CPatrolPathParams::name(u32 index) const
{
    const CPatrolPath::CVertex* vertex = m_path ? m_path->vertex(index) : nullptr;
    if (!vertex)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
            "Can't get name of patrol point number %d in the patrol way %s", index, m_path_name.c_str());
        return ("");
    }
    return vertex->data().name().c_str();
}

bool CPatrolPathParams::terminal(u32 index) const
{
    const CPatrolPath::CVertex* vertex = m_path ? m_path->vertex(index) : nullptr;
    if (!vertex)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
            "Can't check terminality of patrol point number %d in the patrol way %s", index, m_path_name.c_str());
        return (false);
    }
    return (vertex->edges().size() == 0);
}
