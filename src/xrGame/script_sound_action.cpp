////////////////////////////////////////////////////////////////////////////
//	Module 		: script_sound_action.cpp
//	Created 	: 30.09.2003
//  Modified 	: 29.06.2004
//	Author		: Dmitriy Iassenev
//	Description : Script sound action class
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "script_sound_action.h"
#include "ai_space.h"
#include "xrScriptEngine/script_engine.hpp"

CScriptSoundAction::~CScriptSoundAction() {}
void CScriptSoundAction::SetSound(LPCSTR caSoundToPlay)
{
    m_caSoundToPlay = caSoundToPlay;
    m_tGoalType = eGoalTypeSoundAttached;
    m_bStartedToPlay = false;
    if (GEnv.Sound->exists(m_caSoundToPlay.c_str()))
    {
        m_bStartedToPlay = false;
        m_bCompleted = false;
    }
    else
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "File not found \"%s\"!", m_caSoundToPlay.c_str());
        m_bStartedToPlay = true;
        m_bCompleted = true;
    }
}
