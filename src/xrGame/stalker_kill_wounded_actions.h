////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_kill_wounded_actions.h
//	Created 	: 25.05.2006
//  Modified 	: 25.05.2006
//	Author		: Dmitriy Iassenev
//	Description : Stalker kill wounded action classes
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "stalker_combat_actions.h"

//////////////////////////////////////////////////////////////////////////
// CStalkerActionReachWounded
//////////////////////////////////////////////////////////////////////////

class CStalkerActionReachWounded : public CStalkerActionCombatBase
{
protected:
    using inherited = CStalkerActionCombatBase;

public:
    CStalkerActionReachWounded(CAI_Stalker* object, LPCSTR action_name = "");
    void initialize() override;
    void execute() override;
    void finalize() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerActionAimWounded
//////////////////////////////////////////////////////////////////////////

class CStalkerActionAimWounded : public CStalkerActionCombatBase
{
protected:
    using inherited = CStalkerActionCombatBase;

private:
    //	float				m_speed;

public:
    CStalkerActionAimWounded(CAI_Stalker* object, LPCSTR action_name = "");
    void initialize() override;
    void execute() override;
    void finalize() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerActionPrepareWounded
//////////////////////////////////////////////////////////////////////////

class CStalkerActionPrepareWounded : public CStalkerActionCombatBase
{
protected:
    using inherited = CStalkerActionCombatBase;

public:
    CStalkerActionPrepareWounded(CAI_Stalker* object, LPCSTR action_name = "");
    void initialize() override;
    void execute() override;
    void finalize() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerActionKillWounded
//////////////////////////////////////////////////////////////////////////

class CStalkerActionKillWounded : public CStalkerActionCombatBase
{
protected:
    using inherited = CStalkerActionCombatBase;

public:
    CStalkerActionKillWounded(CAI_Stalker* object, LPCSTR action_name = "");
    void initialize() override;
    void execute() override;
    void finalize() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerActionPauseAfterKill
//////////////////////////////////////////////////////////////////////////

class CStalkerActionPauseAfterKill : public CStalkerActionCombatBase
{
protected:
    using inherited = CStalkerActionCombatBase;

public:
    CStalkerActionPauseAfterKill(CAI_Stalker* object, LPCSTR action_name = "");
    void initialize() override;
    void execute() override;
};
