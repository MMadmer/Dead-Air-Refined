////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_combat_actions.h
//	Created 	: 25.03.2004
//  Modified 	: 26.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Stalker combat action classes
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "stalker_combat_action_base.h"
#include "Random.hpp"

class CCoverPoint;

namespace MonsterSpace
{
enum EBodyState : u32;
enum EMovementType : u32;
}

//////////////////////////////////////////////////////////////////////////
// CStalkerActionGetItemToKill
//////////////////////////////////////////////////////////////////////////

class CStalkerActionGetItemToKill : public CStalkerActionCombatBase
{
protected:
    using inherited = CStalkerActionCombatBase;

public:
    CStalkerActionGetItemToKill(CAI_Stalker* object, LPCSTR action_name = "");
    void initialize() override;
    void execute() override;
    void finalize() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerActionMakeItemKilling
//////////////////////////////////////////////////////////////////////////

class CStalkerActionMakeItemKilling : public CStalkerActionCombatBase
{
protected:
    using inherited = CStalkerActionCombatBase;

public:
    CStalkerActionMakeItemKilling(CAI_Stalker* object, LPCSTR action_name = "");
    void initialize() override;
    void execute() override;
    void finalize() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerActionRetreatFromEnemy
//////////////////////////////////////////////////////////////////////////

class CStalkerActionRetreatFromEnemy : public CStalkerActionCombatBase
{
protected:
    using inherited = CStalkerActionCombatBase;

public:
    CStalkerActionRetreatFromEnemy(CAI_Stalker* object, LPCSTR action_name = "");
    void initialize() override;
    void execute() override;
    void finalize() override;
    edge_value_type weight(const CSConditionState& condition0, const CSConditionState& condition1) const override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerActionGetReadyToKill
//////////////////////////////////////////////////////////////////////////

class CStalkerActionGetReadyToKill : public CStalkerActionCombatBase
{
protected:
    using inherited = CStalkerActionCombatBase;

private:
    MonsterSpace::EBodyState m_body_state;
    MonsterSpace::EMovementType m_movement_type;
    bool m_affect_properties;
    bool m_enable_enemy_change;

public:
    CStalkerActionGetReadyToKill(bool affect_properties, CAI_Stalker* object, LPCSTR action_name = "");
    void initialize() override;
    void execute() override;
    void finalize() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerActionKillEnemy
//////////////////////////////////////////////////////////////////////////

class CStalkerActionKillEnemy : public CStalkerActionCombatBase
{
protected:
    using inherited = CStalkerActionCombatBase;

public:
    CStalkerActionKillEnemy(CAI_Stalker* object, LPCSTR action_name = "");
    void initialize() override;
    void execute() override;
    void finalize() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerActionTakeCover
//////////////////////////////////////////////////////////////////////////

class CStalkerActionTakeCover : public CStalkerActionCombatBase
{
protected:
    using inherited = CStalkerActionCombatBase;

private:
    MonsterSpace::EBodyState m_body_state;
    MonsterSpace::EMovementType m_movement_type;

public:
    CStalkerActionTakeCover(CAI_Stalker* object, LPCSTR action_name = "");
    void initialize() override;
    void execute() override;
    void finalize() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerActionLookOut
//////////////////////////////////////////////////////////////////////////

class CStalkerActionLookOut : public CStalkerActionCombatBase
{
protected:
    using inherited = CStalkerActionCombatBase;

private:
    u32 m_last_change_time;
    CRandom32 m_crouch_look_out_random;

public:
    CStalkerActionLookOut(CAI_Stalker* object, LPCSTR action_name = "");
    void initialize() override;
    void execute() override;
    void finalize() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerActionHoldPosition
//////////////////////////////////////////////////////////////////////////

class CStalkerActionHoldPosition : public CStalkerActionCombatBase
{
protected:
    using inherited = CStalkerActionCombatBase;

public:
    CStalkerActionHoldPosition(CAI_Stalker* object, LPCSTR action_name = "");
    void initialize() override;
    void execute() override;
    void finalize() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerActionGetDistance
//////////////////////////////////////////////////////////////////////////

class CStalkerActionGetDistance : public CStalkerActionCombatBase
{
protected:
    using inherited = CStalkerActionCombatBase;

public:
    CStalkerActionGetDistance(CAI_Stalker* object, LPCSTR action_name = "");
    void initialize() override;
    void execute() override;
    void finalize() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerActionDetourEnemy
//////////////////////////////////////////////////////////////////////////

class CStalkerActionDetourEnemy : public CStalkerActionCombatBase
{
private:
    const CCoverPoint* m_enemy_cover;

protected:
    using inherited = CStalkerActionCombatBase;

public:
    CStalkerActionDetourEnemy(CAI_Stalker* object, LPCSTR action_name = "");
    void initialize() override;
    void execute() override;
    void finalize() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerActionSearchEnemy
//////////////////////////////////////////////////////////////////////////

class CStalkerActionSearchEnemy : public CStalkerActionCombatBase
{
private:
    const CCoverPoint* m_enemy_cover;
    u32 m_last_hit_time;

protected:
    using inherited = CStalkerActionCombatBase;

public:
    CStalkerActionSearchEnemy(CAI_Stalker* object, LPCSTR action_name = "");
    void initialize() override;
    void execute() override;
    void finalize() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerActionPostCombatWait
//////////////////////////////////////////////////////////////////////////

class CStalkerActionPostCombatWait : public CStalkerActionCombatBase
{
protected:
    using inherited = CStalkerActionCombatBase;

public:
    CStalkerActionPostCombatWait(CAI_Stalker* object, LPCSTR action_name = "");
    void initialize() override;
    void execute() override;
    void finalize() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerActionHideFromGrenade
//////////////////////////////////////////////////////////////////////////

class CStalkerActionHideFromGrenade : public CStalkerActionCombatBase
{
protected:
    using inherited = CStalkerActionCombatBase;

public:
    CStalkerActionHideFromGrenade(CAI_Stalker* object, LPCSTR action_name = "");
    void initialize() override;
    void execute() override;
    void finalize() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerActionSuddenAttack
//////////////////////////////////////////////////////////////////////////

class CStalkerActionSuddenAttack : public CStalkerActionCombatBase
{
protected:
    using inherited = CStalkerActionCombatBase;

public:
    CStalkerActionSuddenAttack(CAI_Stalker* object, LPCSTR action_name = "");
    void initialize() override;
    void execute() override;
    void finalize() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerActionKillEnemyIfPlayerOnThePath
//////////////////////////////////////////////////////////////////////////

class CStalkerActionKillEnemyIfPlayerOnThePath : public CStalkerActionCombatBase
{
protected:
    using inherited = CStalkerActionCombatBase;

public:
    CStalkerActionKillEnemyIfPlayerOnThePath(CAI_Stalker* object, LPCSTR action_name = "");
    void initialize() override;
    void execute() override;
    void finalize() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerActionCriticalHit
//////////////////////////////////////////////////////////////////////////

class CStalkerActionCriticalHit : public CStalkerActionCombatBase
{
protected:
    using inherited = CStalkerActionCombatBase;

public:
    CStalkerActionCriticalHit(CAI_Stalker* object, LPCSTR action_name = "");
    void initialize() override;
    void execute() override;
    void finalize() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerCombatActionThrowGrenade
//////////////////////////////////////////////////////////////////////////

class CStalkerCombatActionThrowGrenade : public CStalkerActionCombatBase
{
protected:
    using inherited = CStalkerActionCombatBase;

    ALife::_OBJECT_ID m_grenade_id;

public:
    CStalkerCombatActionThrowGrenade(CAI_Stalker* object, LPCSTR action_name = "");
    void initialize() override;
    void execute() override;
    void finalize() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerCombatActionSmartCover
//////////////////////////////////////////////////////////////////////////

class CStalkerCombatActionSmartCover : public CStalkerActionCombatBase
{
private:
    using inherited = CStalkerActionCombatBase;

public:
    CStalkerCombatActionSmartCover(CAI_Stalker* object, LPCSTR action_name = "");
    void initialize() override;
    void execute() override;
    void finalize() override;

private:
    bool m_check_can_kill_enemy;
};
