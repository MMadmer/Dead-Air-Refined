////////////////////////////////////////////////////////////////////////////
//	Module 		: object_actions.h
//	Created 	: 12.03.2004
//  Modified 	: 26.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Object actions
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "creature/action_base.h"

class CPropertyStorage;

class CAI_Stalker;
class CInventoryItem;
class CWeaponMagazined;
class CWeapon;
//////////////////////////////////////////////////////////////////////////
// CObjectActionBase
//////////////////////////////////////////////////////////////////////////

template <typename _item_type>
class CObjectActionBase : public CActionBase<CAI_Stalker>
{
protected:
    using inherited = CActionBase<CAI_Stalker>;
    using _condition_type = GraphEngineSpace::_solver_condition_type;
    using _value_type = GraphEngineSpace::_solver_value_type;

protected:
    _item_type* m_item;

public:
    IC CObjectActionBase(_item_type* item, CAI_Stalker* owner, CPropertyStorage* storage, LPCSTR action_name = "");
    void initialize() override;
    IC void set_property(_condition_type condition_id, _value_type value);
    IC CAI_Stalker& object() const;
    void prevent_weapon_state_switch_ugly();
    void stop_hiding_operation_if_any() const;
};

class CGameObject;

using CSObjectActionBase = CObjectActionBase<CGameObject>;

//////////////////////////////////////////////////////////////////////////
// CObjectActionMember
//////////////////////////////////////////////////////////////////////////

template <typename _item_type>
class CObjectActionMember : public CObjectActionBase<_item_type>
{
protected:
    using inherited = CObjectActionBase<_item_type>;

public:
    using _condition_type = typename inherited::_condition_type;
    using _value_type = typename inherited::_value_type;

protected:
    _condition_type m_condition_id;
    _value_type m_value;

public:
    IC CObjectActionMember(_item_type* item, CAI_Stalker* owner, CPropertyStorage* storage,
        _condition_type condition_id, _value_type value, LPCSTR action_name = "");
    void execute() override;
};

//////////////////////////////////////////////////////////////////////////
// CObjectActionCommand
//////////////////////////////////////////////////////////////////////////

class CObjectActionCommand : public CObjectActionBase<CInventoryItem>
{
protected:
    using inherited = CObjectActionBase<CInventoryItem>;

protected:
    u32 m_command;

public:
    CObjectActionCommand(
        CInventoryItem* item, CAI_Stalker* owner, CPropertyStorage* storage, u32 command, LPCSTR action_name = "");
    void initialize() override;
};

//////////////////////////////////////////////////////////////////////////
// CObjectActionShow
//////////////////////////////////////////////////////////////////////////

class CObjectActionShow : public CObjectActionBase<CInventoryItem>
{
protected:
    using inherited = CObjectActionBase<CInventoryItem>;

private:
    CWeapon* m_weapon;

public:
    CObjectActionShow(CInventoryItem* item, CAI_Stalker* owner, CPropertyStorage* storage, LPCSTR action_name = "");
    void initialize() override;
    void execute() override;
};

//////////////////////////////////////////////////////////////////////////
// CObjectActionHide
//////////////////////////////////////////////////////////////////////////

class CObjectActionHide : public CObjectActionBase<CInventoryItem>
{
protected:
    using inherited = CObjectActionBase<CInventoryItem>;

public:
    CObjectActionHide(CInventoryItem* item, CAI_Stalker* owner, CPropertyStorage* storage, LPCSTR action_name = "");
    void execute() override;
    void finalize() override;
};

//////////////////////////////////////////////////////////////////////////
// CObjectActionReload
//////////////////////////////////////////////////////////////////////////

class CObjectActionReload : public CObjectActionBase<CInventoryItem>
{
protected:
    using inherited = CObjectActionBase<CInventoryItem>;

protected:
    _condition_type m_type;

public:
    CObjectActionReload(CInventoryItem* item, CAI_Stalker* owner, CPropertyStorage* storage, _condition_type type,
        LPCSTR action_name = "");
    void initialize() override;
    void execute() override;
};

//////////////////////////////////////////////////////////////////////////
// CObjectActionFire
//////////////////////////////////////////////////////////////////////////

class CObjectActionFire : public CObjectActionBase<CInventoryItem>
{
protected:
    using inherited = CObjectActionBase<CInventoryItem>;

protected:
    _condition_type m_type;

public:
    CObjectActionFire(CInventoryItem* item, CAI_Stalker* owner, CPropertyStorage* storage, _condition_type type,
        LPCSTR action_name = "");
    void initialize() override;
    void execute() override;
    void finalize() override;
};

//////////////////////////////////////////////////////////////////////////
// CObjectActionFireNoReload
//////////////////////////////////////////////////////////////////////////

class CObjectActionFireNoReload : public CObjectActionBase<CInventoryItem>
{
protected:
    using inherited = CObjectActionBase<CInventoryItem>;

protected:
    _condition_type m_type;
    bool m_fired;

public:
    CObjectActionFireNoReload(CInventoryItem* item, CAI_Stalker* owner, CPropertyStorage* storage, _condition_type type,
        LPCSTR action_name = "");
    void initialize() override;
    void execute() override;
    void finalize() override;
};

//////////////////////////////////////////////////////////////////////////
// CObjectActionStrapping
//////////////////////////////////////////////////////////////////////////

class CObjectActionStrapping : public CObjectActionBase<CInventoryItem>
{
protected:
    using inherited = CObjectActionBase<CInventoryItem>;

private:
    bool m_callback_removed;

private:
    void on_animation_end();

public:
    CObjectActionStrapping(
        CInventoryItem* item, CAI_Stalker* owner, CPropertyStorage* storage, LPCSTR action_name = "");
    ~CObjectActionStrapping() override;
    void initialize() override;
    void execute() override;
    void finalize() override;
};

//////////////////////////////////////////////////////////////////////////
// CObjectActionStrappingToIdle
//////////////////////////////////////////////////////////////////////////

class CObjectActionStrappingToIdle : public CObjectActionBase<CInventoryItem>
{
protected:
    using inherited = CObjectActionBase<CInventoryItem>;

private:
    bool m_callback_removed;

private:
    void on_animation_end();

public:
    CObjectActionStrappingToIdle(
        CInventoryItem* item, CAI_Stalker* owner, CPropertyStorage* storage, LPCSTR action_name = "");
    ~CObjectActionStrappingToIdle() override;
    void initialize() override;
    void execute() override;
    void finalize() override;
};

//////////////////////////////////////////////////////////////////////////
// CObjectActionUnstrapping
//////////////////////////////////////////////////////////////////////////

class CObjectActionUnstrapping : public CObjectActionBase<CInventoryItem>
{
protected:
    using inherited = CObjectActionBase<CInventoryItem>;

private:
    bool m_callback_removed;

private:
    void on_animation_end();

public:
    CObjectActionUnstrapping(
        CInventoryItem* item, CAI_Stalker* owner, CPropertyStorage* storage, LPCSTR action_name = "");
    ~CObjectActionUnstrapping() override;
    void initialize() override;
    void execute() override;
    void finalize() override;
};

//////////////////////////////////////////////////////////////////////////
// CObjectActionUnstrappingToIdle
//////////////////////////////////////////////////////////////////////////

class CObjectActionUnstrappingToIdle : public CObjectActionBase<CInventoryItem>
{
protected:
    using inherited = CObjectActionBase<CInventoryItem>;

private:
    bool m_callback_removed;

private:
    void on_animation_end();

public:
    CObjectActionUnstrappingToIdle(
        CInventoryItem* item, CAI_Stalker* owner, CPropertyStorage* storage, LPCSTR action_name = "");
    ~CObjectActionUnstrappingToIdle() override;
    void initialize() override;
    void execute() override;
    void finalize() override;
};

//////////////////////////////////////////////////////////////////////////
// CObjectActionQueueWait
//////////////////////////////////////////////////////////////////////////

class CObjectActionQueueWait : public CObjectActionBase<CInventoryItem>
{
protected:
    using inherited = CObjectActionBase<CInventoryItem>;

protected:
    _condition_type m_type;
    CWeaponMagazined* m_magazined;

public:
    CObjectActionQueueWait(CInventoryItem* item, CAI_Stalker* owner, CPropertyStorage* storage, _condition_type type,
        LPCSTR action_name = "");
    void initialize() override;
    void execute() override;
    void finalize() override;
};

//////////////////////////////////////////////////////////////////////////
// CObjectActionSwitch
//////////////////////////////////////////////////////////////////////////

class CObjectActionSwitch : public CObjectActionBase<CInventoryItem>
{
protected:
    using inherited = CObjectActionBase<CInventoryItem>;

protected:
    _condition_type m_type;

public:
    CObjectActionSwitch(CInventoryItem* item, CAI_Stalker* owner, CPropertyStorage* storage, _condition_type type,
        LPCSTR action_name = "");
    void initialize() override;
    void execute() override;
    void finalize() override;
};

//////////////////////////////////////////////////////////////////////////
// CObjectActionDrop
//////////////////////////////////////////////////////////////////////////

class CObjectActionDrop : public CObjectActionBase<CInventoryItem>
{
protected:
    using inherited = CObjectActionBase<CInventoryItem>;

public:
    CObjectActionDrop(CInventoryItem* item, CAI_Stalker* owner, CPropertyStorage* storage, LPCSTR action_name = "");
    void initialize() override;
};

//////////////////////////////////////////////////////////////////////////
// CObjectActionAim
//////////////////////////////////////////////////////////////////////////

class CObjectActionAim : public CObjectActionMember<CInventoryItem>
{
protected:
    using inherited = CObjectActionMember<CInventoryItem>;

private:
    CWeaponMagazined* m_weapon;

public:
    CObjectActionAim(CInventoryItem* item, CAI_Stalker* owner, CPropertyStorage* storage, _condition_type condition_id,
        _value_type value, LPCSTR action_name = "");
    void initialize() override;
    void execute() override;
};

//////////////////////////////////////////////////////////////////////////
// CObjectActionIdle
//////////////////////////////////////////////////////////////////////////

class CObjectActionIdle : public CObjectActionBase<CInventoryItem>
{
protected:
    using inherited = CObjectActionBase<CInventoryItem>;

public:
    CObjectActionIdle(CInventoryItem* item, CAI_Stalker* owner, CPropertyStorage* storage, LPCSTR action_name = "");
    void initialize() override;
};

//////////////////////////////////////////////////////////////////////////
// CObjectActionIdleMissile
//////////////////////////////////////////////////////////////////////////

class CObjectActionIdleMissile : public CObjectActionBase<CInventoryItem>
{
protected:
    using inherited = CObjectActionBase<CInventoryItem>;

public:
    CObjectActionIdleMissile(
        CInventoryItem* item, CAI_Stalker* owner, CPropertyStorage* storage, LPCSTR action_name = "");
    void initialize() override;
};

//////////////////////////////////////////////////////////////////////////
// CObjectActionThrowMissile
//////////////////////////////////////////////////////////////////////////

class CObjectActionThrowMissile : public CObjectActionBase<CInventoryItem>
{
protected:
    using inherited = CObjectActionBase<CInventoryItem>;

public:
    CObjectActionThrowMissile(
        CInventoryItem* item, CAI_Stalker* owner, CPropertyStorage* storage, LPCSTR action_name = "");
    void initialize() override;
    void execute() override;
};
#include "creature/object_actions_inline.h"
