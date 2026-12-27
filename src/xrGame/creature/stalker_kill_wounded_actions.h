////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_kill_wounded_actions.h
//	Created 	: 25.05.2006
//  Modified 	: 25.05.2006
//	Author		: Dmitriy Iassenev
//	Description : Stalker kill wounded action classes
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "creature/stalker_combat_action_base.h"

class CAI_Stalker;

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

private:
    u32 m_started{};
    int m_rounds{}; // of the weapon, when it was seen last
    u16 m_weapon{u16(-1)};
    bool m_fired{};

    // The round meant for the victim has left, or no round is going to.
    bool blow_is_due();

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
