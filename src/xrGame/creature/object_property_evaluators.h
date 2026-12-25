////////////////////////////////////////////////////////////////////////////
//	Module 		: object_property_evaluators.h
//	Created 	: 12.03.2004
//  Modified 	: 26.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Object property evaluators
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "creature/property_evaluator_const.h"
#include "creature/property_evaluator_member.h"
#include "creature/property_evaluator.h"

class CGameObject;
class CAI_Stalker;
class CWeapon;
class CMissile;
class CWeaponMagazined;

using CObjectPropertyEvaluatorMember = CPropertyEvaluatorMember<CAI_Stalker>;

//////////////////////////////////////////////////////////////////////////
// CObjectPropertyEvaluatorBase
//////////////////////////////////////////////////////////////////////////

template <typename _item_type>
class CObjectPropertyEvaluatorBase : public CPropertyEvaluator<CAI_Stalker>
{
protected:
    using inherited = CPropertyEvaluator<CAI_Stalker>;
    _item_type* m_item;

public:
    IC CObjectPropertyEvaluatorBase(_item_type* item, CAI_Stalker* owner);
    IC CAI_Stalker& object() const;
};

using CSObjectPropertyEvaluatorBase = CObjectPropertyEvaluatorBase<CGameObject>;
using CObjectPropertyEvaluatorConst = CPropertyEvaluatorConst<CAI_Stalker>;

//////////////////////////////////////////////////////////////////////////
// CObjectPropertyEvaluatorState
//////////////////////////////////////////////////////////////////////////

class CObjectPropertyEvaluatorState : public CObjectPropertyEvaluatorBase<CWeapon>
{
protected:
    using inherited = CObjectPropertyEvaluatorBase<CWeapon>;
    u32 m_state;
    bool m_equality;

public:
    CObjectPropertyEvaluatorState(CWeapon* item, CAI_Stalker* owner, u32 state, bool equality = true);
    _value_type evaluate() override;
};

class CObjectPropertyEvaluatorWeaponHidden : public CObjectPropertyEvaluatorBase<CWeapon>
{
protected:
    using inherited = CObjectPropertyEvaluatorBase<CWeapon>;

public:
    CObjectPropertyEvaluatorWeaponHidden(CWeapon* item, CAI_Stalker* owner);
    _value_type evaluate() override;
};

//////////////////////////////////////////////////////////////////////////
// CObjectPropertyEvaluatorAmmo
//////////////////////////////////////////////////////////////////////////

class CObjectPropertyEvaluatorAmmo : public CObjectPropertyEvaluatorBase<CWeapon>
{
protected:
    using inherited = CObjectPropertyEvaluatorBase<CWeapon>;
    u32 m_ammo_type;

public:
    CObjectPropertyEvaluatorAmmo(CWeapon* item, CAI_Stalker* owner, u32 ammo_type);
    _value_type evaluate() override;
};

//////////////////////////////////////////////////////////////////////////
// CObjectPropertyEvaluatorEmpty
//////////////////////////////////////////////////////////////////////////

class CObjectPropertyEvaluatorEmpty : public CObjectPropertyEvaluatorBase<CWeapon>
{
protected:
    using inherited = CObjectPropertyEvaluatorBase<CWeapon>;
    u32 m_ammo_type;

public:
    CObjectPropertyEvaluatorEmpty(CWeapon* item, CAI_Stalker* owner, u32 ammo_type);
    _value_type evaluate() override;
};

//////////////////////////////////////////////////////////////////////////
// CObjectPropertyEvaluatorFull
//////////////////////////////////////////////////////////////////////////

class CObjectPropertyEvaluatorFull : public CObjectPropertyEvaluatorBase<CWeapon>
{
protected:
    using inherited = CObjectPropertyEvaluatorBase<CWeapon>;
    u32 m_ammo_type;

public:
    CObjectPropertyEvaluatorFull(CWeapon* item, CAI_Stalker* owner, u32 ammo_type);
    _value_type evaluate() override;
};

//////////////////////////////////////////////////////////////////////////
// CObjectPropertyEvaluatorReady
//////////////////////////////////////////////////////////////////////////

class CObjectPropertyEvaluatorReady : public CObjectPropertyEvaluatorBase<CWeapon>
{
protected:
    using inherited = CObjectPropertyEvaluatorBase<CWeapon>;
    u32 m_ammo_type;

public:
    CObjectPropertyEvaluatorReady(CWeapon* item, CAI_Stalker* owner, u32 ammo_type);
    _value_type evaluate() override;
};

//////////////////////////////////////////////////////////////////////////
// CObjectPropertyEvaluatorQueue
//////////////////////////////////////////////////////////////////////////

class CObjectPropertyEvaluatorQueue : public CObjectPropertyEvaluatorBase<CWeapon>
{
protected:
    using inherited = CObjectPropertyEvaluatorBase<CWeapon>;

protected:
    u32 m_type;
    CWeaponMagazined* m_magazined;

public:
    CObjectPropertyEvaluatorQueue(CWeapon* item, CAI_Stalker* owner, u32 type);
    _value_type evaluate() override;
};

//////////////////////////////////////////////////////////////////////////
// CObjectPropertyEvaluatorNoItems
//////////////////////////////////////////////////////////////////////////

class CObjectPropertyEvaluatorNoItems : public CPropertyEvaluator<CAI_Stalker>
{
protected:
    using inherited = CPropertyEvaluator<CAI_Stalker>;

public:
    CObjectPropertyEvaluatorNoItems(CAI_Stalker* owner);
    _value_type evaluate() override;
    IC CAI_Stalker& object() const;
};

//////////////////////////////////////////////////////////////////////////
// CObjectPropertyEvaluatorMissile
//////////////////////////////////////////////////////////////////////////

class CObjectPropertyEvaluatorMissile : public CObjectPropertyEvaluatorBase<CMissile>
{
protected:
    using inherited = CObjectPropertyEvaluatorBase<CMissile>;
    u32 m_state;
    bool m_equality;

public:
    CObjectPropertyEvaluatorMissile(CMissile* item, CAI_Stalker* owner, u32 state, bool equality = true);
    _value_type evaluate() override;
};

//////////////////////////////////////////////////////////////////////////
// CObjectPropertyEvaluatorMissileStarted
//////////////////////////////////////////////////////////////////////////

class CObjectPropertyEvaluatorMissileStarted : public CObjectPropertyEvaluatorBase<CMissile>
{
protected:
    using inherited = CObjectPropertyEvaluatorBase<CMissile>;
    u32 m_state;
    bool m_equality;

public:
    CObjectPropertyEvaluatorMissileStarted(CMissile* item, CAI_Stalker* owner);
    _value_type evaluate() override;
};

//////////////////////////////////////////////////////////////////////////
// CObjectPropertyEvaluatorMissileHidden
//////////////////////////////////////////////////////////////////////////

class CObjectPropertyEvaluatorMissileHidden : public CObjectPropertyEvaluatorBase<CMissile>
{
protected:
    using inherited = CObjectPropertyEvaluatorBase<CMissile>;
    u32 m_state;
    bool m_equality;

public:
    CObjectPropertyEvaluatorMissileHidden(CMissile* item, CAI_Stalker* owner);
    _value_type evaluate() override;
};

#include "creature/object_property_evaluators_inline.h"
