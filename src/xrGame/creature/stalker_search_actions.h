////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_search_actions.h
//	Created 	: 25.03.2004
//  Modified 	: 08.10.2007
//	Author		: Dmitriy Iassenev
//	Description : stalker search enemy action classes
////////////////////////////////////////////////////////////////////////////

#include "creature/stalker_combat_action_base.h"

class CAI_Stalker;
class CPropertyStorage;

#ifndef STALKER_SEARCH_ACTIONS_H_INCLUDED
#define STALKER_SEARCH_ACTIONS_H_INCLUDED

#include "creature/stalker_combat_action_base.h"

class CCoverPoint;

//////////////////////////////////////////////////////////////////////////
// CStalkerActionReachEnemyLocation
//////////////////////////////////////////////////////////////////////////

class CStalkerActionReachEnemyLocation : public CStalkerActionCombatBase
{
private:
    CPropertyStorage* m_combat_storage;
    u32 m_last_hit_time;

protected:
    using inherited = CStalkerActionCombatBase;

public:
    CStalkerActionReachEnemyLocation(CAI_Stalker* object, CPropertyStorage* combat_storage, LPCSTR action_name = "");
    void initialize() override;
    void execute() override;
    void finalize() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerActionReachAmbushLocation
//////////////////////////////////////////////////////////////////////////

class CStalkerActionReachAmbushLocation : public CStalkerActionCombatBase
{
private:
    CPropertyStorage* m_combat_storage;
    u32 m_last_hit_time;
    bool m_lost_said{};

protected:
    using inherited = CStalkerActionCombatBase;

public:
    CStalkerActionReachAmbushLocation(CAI_Stalker* object, CPropertyStorage* combat_storage, LPCSTR action_name = "");
    void initialize() override;
    void execute() override;
    void finalize() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerActionHoldAmbushLocation
//////////////////////////////////////////////////////////////////////////

class CStalkerActionHoldAmbushLocation : public CStalkerActionCombatBase
{
private:
    CPropertyStorage* m_combat_storage;
    u32 m_last_hit_time;

protected:
    using inherited = CStalkerActionCombatBase;

public:
    CStalkerActionHoldAmbushLocation(CAI_Stalker* object, CPropertyStorage* combat_storage, LPCSTR action_name = "");
    void initialize() override;
    void execute() override;
    void finalize() override;
};

#endif // STALKER_SEARCH_ACTIONS_H_INCLUDED
