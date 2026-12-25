////////////////////////////////////////////////////////////////////////////
//	Module 		: script_hit.cpp
//	Created 	: 06.02.2004
//  Modified 	: 24.06.2004
//	Author		: Dmitriy Iassenev
//	Description : XRay Script hit class
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "object/script_hit.h"
#include "xrScriptEngine/script_engine.hpp"

CScriptHit::~CScriptHit() {}

ALife::EHitType CScriptHit::type(ALife::EHitType otherwise) const
{
    return script_hit_type_known("hit : type", u32(m_tHitType)) ? ALife::EHitType(m_tHitType) : otherwise;
}

bool script_hit_type_known(pcstr method, u32 type)
{
    if (type < ALife::eHitTypeMax)
        return true;

    GEnv.ScriptEngine->script_log(LuaMessageType::Error, "%s : there is no type of a hit %d", method, s32(type));
    return false;
}
