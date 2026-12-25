////////////////////////////////////////////////////////////////////////////
//	Module 		: object_handler_planner.h
//	Created 	: 11.03.2004
//  Modified 	: 01.12.2004
//	Author		: Dmitriy Iassenev
//	Description : Object handler action planner
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "creature/action_planner.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "creature/action_base.h"
#include "base/ai_monster_space.h"
#include "base/object_handler_space.h"

class CGameObject;

class CAI_Stalker;
class CInventoryItem;
class CWeapon;
class CMissile;

namespace ObjectHandlerSpace
{
enum EWorldProperties : u32;
};

namespace MonsterSpace
{
enum EObjectAction : u32;
};

class CObjectHandlerPlanner : public CActionPlanner<CAI_Stalker, true>
{
public:
    using inherited = CActionPlanner<CAI_Stalker, true>;
    using _value_type = GraphEngineSpace::_solver_value_type;
    using _condition_type = GraphEngineSpace::_solver_condition_type;
    using EWorldProperties = ObjectHandlerSpace::EWorldProperties;
    using EObjectAction = MonsterSpace::EObjectAction;
    using CSActionBase = CActionBase<CAI_Stalker>;

private:
    u32 m_min_queue_size;
    u32 m_max_queue_size;
    u32 m_min_queue_interval;
    u32 m_max_queue_interval;
    u32 m_queue_size;
    u32 m_queue_interval;
    u32 m_next_time_change;

private:
    void add_evaluators(CWeapon* weapon);
    void add_operators(CWeapon* weapon);
    void add_evaluators(CMissile* missile);
    void add_operators(CMissile* missile);
    void remove_evaluators(IGameObject* object);
    void remove_operators(IGameObject* object);
    void init_storage();
    IC EWorldProperties object_property(EObjectAction object_action) const;
public:
    LPCSTR action2string(const _action_id_type& action_id) override;
    LPCSTR property2string(const _condition_type& property_id) override;

public:
    IC _condition_type uid(const u32 id1, const u32 id0) const;
    IC bool object_action(_condition_type action_id, IGameObject* object);
    IC u16 current_action_object_id() const;
    IC u32 current_action_state_id() const;
    IC u16 action_object_id(_condition_type action_id) const;
    IC u32 action_state_id(_condition_type action_id) const;
    IC void add_condition(CSActionBase* action, u16 id, EWorldProperties property, _value_type value);
    IC void add_effect(CSActionBase* action, u16 id, EWorldProperties property, _value_type value);
    IC CAI_Stalker& object() const;

public:
    void setup(CAI_Stalker* object) override;
    void update() override;
    void add_item(CInventoryItem* inventory_item);
    void remove_item(CInventoryItem* inventory_item);
    void set_goal(EObjectAction object_action, CGameObject* game_object, u32 min_queue_size, u32 max_queue_size,
        u32 min_queue_interval, u32 max_queue_interval);
};

#include "creature/object_handler_planner_inline.h"
