////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_alife_task_actions.h
//	Created 	: 25.10.2004
//  Modified 	: 25.10.2004
//	Author		: Dmitriy Iassenev
//	Description : Stalker alife task action classes
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "creature/stalker_base_action.h"

class CAI_Stalker;

class CAI_Trader;

//////////////////////////////////////////////////////////////////////////
// CStalkerActionSolveZonePuzzle
//////////////////////////////////////////////////////////////////////////

class CStalkerActionSolveZonePuzzle : public CStalkerActionBase
{
protected:
    using inherited = CStalkerActionBase;

protected:
    u32 m_stop_weapon_handling_time;

public:
    CStalkerActionSolveZonePuzzle(CAI_Stalker* object, LPCSTR action_name = "");
    void initialize() override;
    void execute() override;
    void finalize() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerActionSmartTerrain
//////////////////////////////////////////////////////////////////////////

class CStalkerActionSmartTerrain : public CStalkerActionBase
{
protected:
    using inherited = CStalkerActionBase;

public:
    CStalkerActionSmartTerrain(CAI_Stalker* object, LPCSTR action_name = "");
    void initialize() override;
    void execute() override;
    void finalize() override;
};
