////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_property_evaluators.h
//	Created 	: 25.03.2004
//  Modified 	: 26.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Stalker property evaluators classes
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "wrapper_abstract.h"
#include "property_evaluator_const.h"
#include "property_evaluator_member.h"
#include "danger_object.h"
#include "smart_cover.h"
#include "xrGame/ai/stalker/ai_stalker.h"

class CAI_Stalker;

using CStalkerPropertyEvaluator = CWrapperAbstract2<CAI_Stalker, CPropertyEvaluator>;
using CStalkerPropertyEvaluatorConst = CWrapperAbstract2<CAI_Stalker, CPropertyEvaluatorConst>;
using CStalkerPropertyEvaluatorMember = CWrapperAbstract2<CAI_Stalker, CPropertyEvaluatorMember>;

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorALife
//////////////////////////////////////////////////////////////////////////

class CStalkerPropertyEvaluatorALife : public CStalkerPropertyEvaluator
{
protected:
    using inherited = CStalkerPropertyEvaluator;

public:
    CStalkerPropertyEvaluatorALife(CAI_Stalker* object = nullptr, LPCSTR evaluator_name = "");
    _value_type evaluate() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorAlive
//////////////////////////////////////////////////////////////////////////

class CStalkerPropertyEvaluatorAlive : public CStalkerPropertyEvaluator
{
protected:
    using inherited = CStalkerPropertyEvaluator;

public:
    CStalkerPropertyEvaluatorAlive(CAI_Stalker* object = nullptr, LPCSTR evaluator_name = "");
    _value_type evaluate() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorItems
//////////////////////////////////////////////////////////////////////////

class CStalkerPropertyEvaluatorItems : public CStalkerPropertyEvaluator
{
protected:
    using inherited = CStalkerPropertyEvaluator;

public:
    CStalkerPropertyEvaluatorItems(CAI_Stalker* object = nullptr, LPCSTR evaluator_name = "");
    _value_type evaluate() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorEnemies
//////////////////////////////////////////////////////////////////////////

class CStalkerPropertyEvaluatorEnemies : public CStalkerPropertyEvaluator
{
protected:
    using inherited = CStalkerPropertyEvaluator;

protected:
    u32 m_time_to_wait;
    const bool* m_dont_wait;

public:
    CStalkerPropertyEvaluatorEnemies(
        CAI_Stalker* object = nullptr, LPCSTR evaluator_name = "", u32 time_to_wait = 0, const bool* dont_wait = nullptr);
    _value_type evaluate() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorSeeEnemy
//////////////////////////////////////////////////////////////////////////

class CStalkerPropertyEvaluatorSeeEnemy : public CStalkerPropertyEvaluator
{
protected:
    using inherited = CStalkerPropertyEvaluator;

public:
    CStalkerPropertyEvaluatorSeeEnemy(CAI_Stalker* object = nullptr, LPCSTR evaluator_name = "");
    _value_type evaluate() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorEnemySeeMe
//////////////////////////////////////////////////////////////////////////

class CStalkerPropertyEvaluatorEnemySeeMe : public CStalkerPropertyEvaluator
{
protected:
    using inherited = CStalkerPropertyEvaluator;

public:
    CStalkerPropertyEvaluatorEnemySeeMe(CAI_Stalker* object = nullptr, LPCSTR evaluator_name = "");
    _value_type evaluate() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorItemToKill
//////////////////////////////////////////////////////////////////////////

class CStalkerPropertyEvaluatorItemToKill : public CStalkerPropertyEvaluator
{
protected:
    using inherited = CStalkerPropertyEvaluator;

public:
    CStalkerPropertyEvaluatorItemToKill(CAI_Stalker* object = nullptr, LPCSTR evaluator_name = "");
    _value_type evaluate() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorItemCanKill
//////////////////////////////////////////////////////////////////////////

class CStalkerPropertyEvaluatorItemCanKill : public CStalkerPropertyEvaluator
{
protected:
    using inherited = CStalkerPropertyEvaluator;

public:
    CStalkerPropertyEvaluatorItemCanKill(CAI_Stalker* object = nullptr, LPCSTR evaluator_name = "");
    _value_type evaluate() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorFoundItemToKill
//////////////////////////////////////////////////////////////////////////

class CStalkerPropertyEvaluatorFoundItemToKill : public CStalkerPropertyEvaluator
{
protected:
    using inherited = CStalkerPropertyEvaluator;

public:
    CStalkerPropertyEvaluatorFoundItemToKill(CAI_Stalker* object = nullptr, LPCSTR evaluator_name = "");
    _value_type evaluate() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorFoundAmmo
//////////////////////////////////////////////////////////////////////////

class CStalkerPropertyEvaluatorFoundAmmo : public CStalkerPropertyEvaluator
{
protected:
    using inherited = CStalkerPropertyEvaluator;

public:
    CStalkerPropertyEvaluatorFoundAmmo(CAI_Stalker* object = nullptr, LPCSTR evaluator_name = "");
    _value_type evaluate() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorReadyToKill
//////////////////////////////////////////////////////////////////////////

class CStalkerPropertyEvaluatorReadyToKill : public CStalkerPropertyEvaluator
{
protected:
    using inherited = CStalkerPropertyEvaluator;

private:
    u32 m_min_ammo_count;

public:
    CStalkerPropertyEvaluatorReadyToKill(CAI_Stalker* object = nullptr, LPCSTR evaluator_name = "", u32 min_ammo_count = 0);
    _value_type evaluate() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorReadyToKillSmartCover
//////////////////////////////////////////////////////////////////////////

class CStalkerPropertyEvaluatorReadyToKillSmartCover : public CStalkerPropertyEvaluatorReadyToKill
{
protected:
    using inherited = CStalkerPropertyEvaluatorReadyToKill;

public:
    CStalkerPropertyEvaluatorReadyToKillSmartCover(
        CAI_Stalker* object = nullptr, LPCSTR evaluator_name = "", u32 min_ammo_count = 0);
    _value_type evaluate() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorReadyToDetour
//////////////////////////////////////////////////////////////////////////

class CStalkerPropertyEvaluatorReadyToDetour : public CStalkerPropertyEvaluator
{
protected:
    using inherited = CStalkerPropertyEvaluator;

public:
    CStalkerPropertyEvaluatorReadyToDetour(CAI_Stalker* object = nullptr, LPCSTR evaluator_name = "");
    _value_type evaluate() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorAnomaly
//////////////////////////////////////////////////////////////////////////

class CStalkerPropertyEvaluatorAnomaly : public CStalkerPropertyEvaluator
{
protected:
    using inherited = CStalkerPropertyEvaluator;

public:
    CStalkerPropertyEvaluatorAnomaly(CAI_Stalker* object = nullptr, LPCSTR evaluator_name = "");
    _value_type evaluate() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorInsideAnomaly
//////////////////////////////////////////////////////////////////////////

class CStalkerPropertyEvaluatorInsideAnomaly : public CStalkerPropertyEvaluator
{
protected:
    using inherited = CStalkerPropertyEvaluator;

public:
    CStalkerPropertyEvaluatorInsideAnomaly(CAI_Stalker* object = nullptr, LPCSTR evaluator_name = "");
    _value_type evaluate() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorPanic
//////////////////////////////////////////////////////////////////////////

class CStalkerPropertyEvaluatorPanic : public CStalkerPropertyEvaluator
{
protected:
    using inherited = CStalkerPropertyEvaluator;

public:
    CStalkerPropertyEvaluatorPanic(CAI_Stalker* object = nullptr, LPCSTR evaluator_name = "");
    _value_type evaluate() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorSmartTerrainTask
//////////////////////////////////////////////////////////////////////////

class CStalkerPropertyEvaluatorSmartTerrainTask : public CStalkerPropertyEvaluator
{
protected:
    using inherited = CStalkerPropertyEvaluator;

public:
    CStalkerPropertyEvaluatorSmartTerrainTask(CAI_Stalker* object = nullptr, LPCSTR evaluator_name = "");
    _value_type evaluate() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorEnemyReached
//////////////////////////////////////////////////////////////////////////

class CStalkerPropertyEvaluatorEnemyReached : public CStalkerPropertyEvaluator
{
protected:
    using inherited = CStalkerPropertyEvaluator;

public:
    CStalkerPropertyEvaluatorEnemyReached(CAI_Stalker* object = nullptr, LPCSTR evaluator_name = "");
    _value_type evaluate() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorPlayerOnThePath
//////////////////////////////////////////////////////////////////////////

class CStalkerPropertyEvaluatorPlayerOnThePath : public CStalkerPropertyEvaluator
{
protected:
    using inherited = CStalkerPropertyEvaluator;

public:
    CStalkerPropertyEvaluatorPlayerOnThePath(CAI_Stalker* object = nullptr, LPCSTR evaluator_name = "");
    _value_type evaluate() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorEnemyCriticallyWounded
//////////////////////////////////////////////////////////////////////////

class CStalkerPropertyEvaluatorEnemyCriticallyWounded : public CStalkerPropertyEvaluator
{
protected:
    using inherited = CStalkerPropertyEvaluator;

public:
    CStalkerPropertyEvaluatorEnemyCriticallyWounded(CAI_Stalker* object = nullptr, LPCSTR evaluator_name = "");
    _value_type evaluate() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorShouldThrowGrenade
//////////////////////////////////////////////////////////////////////////

class CStalkerPropertyEvaluatorShouldThrowGrenade : public CStalkerPropertyEvaluator
{
protected:
    using inherited = CStalkerPropertyEvaluator;

public:
    CStalkerPropertyEvaluatorShouldThrowGrenade(CAI_Stalker* object = nullptr, LPCSTR evaluator_name = "");
    _value_type evaluate() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorTooFarToKillEnemy
//////////////////////////////////////////////////////////////////////////

class CStalkerPropertyEvaluatorTooFarToKillEnemy : public CStalkerPropertyEvaluator
{
protected:
    using inherited = CStalkerPropertyEvaluator;

public:
    CStalkerPropertyEvaluatorTooFarToKillEnemy(CAI_Stalker* object = nullptr, LPCSTR evaluator_name = "");
    _value_type evaluate() override;
};

//////////////////////////////////////////////////////////////////////////
// CStalkerPropertyEvaluatorLowCover
//////////////////////////////////////////////////////////////////////////

class CStalkerPropertyEvaluatorLowCover : public CStalkerPropertyEvaluator
{
protected:
    using inherited = CStalkerPropertyEvaluator;

public:
    CStalkerPropertyEvaluatorLowCover(CAI_Stalker* object = nullptr, LPCSTR evaluator_name = "");
    _value_type evaluate() override;
};

#include "stalker_property_evaluators_inline.h"
