////////////////////////////////////////////////////////////////////////////
//	Module 		: smart_cover_loophole_planner_actions.cpp
//	Created 		: 04.09.2007
//	Author		: Alexander Dudin
//	Description 	: Smart cover loophole planner action classes
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "creature/smart_cover_loophole_planner_actions.h"
#include "object/GameObject.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "creature/ai/stalker/ai_stalker_impl.h"
#include "creature/smart_cover_loophole.h"
#include "creature/memory_manager.h"
#include "creature/enemy_manager.h"
#include "base/ai_monster_space.h"
#include "base/object_handler_space.h"
#include "creature/smart_cover_animation_planner.h"
#include "base/property_storage.h"
#include "creature/stalker_movement_manager_smart_cover.h"
#include "creature/sight_manager.h"
#include "creature/smart_cover.h"
#include "base/sight_manager_space.h"
#include "creature/stalker_animation_manager.h"
#include "item/inventory_item.h"
#include "item/Weapon.h"
#include "object/visual_memory_manager.h"
#include "creature/da_ai_knowledge.h"
#include "creature/da_ai_tactics.h"
#include "creature/action_planner.h"
#include "creature/CustomMonster.h"
#include "object/entity_alive.h"
#include "creature/object_handler.h"
#include "creature/setup_manager.h"
#include "creature/sight_action.h"
#include "creature/stalker_base_action.h"
#include "creature/stalker_combat_action_base.h"
#include "creature/stalker_movement_manager_base.h"
#include "creature/stalker_movement_params.h"
#include "creature/smart_cover_data.h"

namespace
{
// Null when there is no list, and the NPC goes on without an animation.
shared_str random_animation(xr_vector<shared_str> const* animations)
{
    return animations ? Random.pick(*animations) : shared_str();
}

// A scripted fire object is the script's own instruction: the NPC turns to what it knows of it, else to where the
// script put it.
Fvector fire_object_position(CAI_Stalker const& stalker, CGameObject const& fire_object)
{
    return DaAi::Know::knows(stalker, &fire_object) ? DaAi::Know::known_position(stalker, fire_object) :
                                                      fire_object.Position();
}

// The selected enemy out of own sight: honest suppression bursts go at the own last-seen point (F5), never at a
// belief a report or a sound refreshed; otherwise the NPC only looks at the belief and the fire gate holds the trigger.
Fvector unseen_enemy_point(CAI_Stalker const& stalker, CEntityAlive const& enemy)
{
    Fvector point;
    if (DaAi::Tactics::fire_mode(stalker, &enemy) == DaAi::Tactics::FireMode::suppress &&
        DaAi::Tactics::suppress_point(stalker, point))
    {
        return point;
    }
    return stalker.memory().memory_position(&enemy);
}
} // namespace

namespace smart_cover
{
using namespace MonsterSpace;
using namespace StalkerDecisionSpace;
using namespace ObjectHandlerSpace;

loophole_action_base::loophole_action_base(CAI_Stalker* object, LPCSTR action_name) : inherited(object, action_name) {}
Fvector loophole_action_base::nearest_loophole_direction(Fvector const& position) const
{
    stalker_movement_manager_smart_cover& movement = object().movement();

    VERIFY(movement.current_params().cover());
    VERIFY(movement.current_params().cover_loophole());

    auto const& cover = *movement.current_params().cover();
    auto const& loophole = *movement.current_params().cover_loophole();
    Fvector fov_direction = cover.fov_direction(loophole);
    float half_fov = .5f * loophole.fov();
    float h, p;
    fov_direction.getHP(h, p);
    Fvector fov_direction_left = Fvector().setHP(h - half_fov, p);
    Fvector fov_direction_right = Fvector().setHP(h + half_fov, p);

    Fvector fov_position = cover.fov_position(loophole);
    Fvector direction = Fvector().sub(position, fov_position);
    direction.normalize();

    if (fov_direction_left.dotproduct(direction) > fov_direction_right.dotproduct(direction))
        return (fov_direction_left);

    return (fov_direction_right);
}

void loophole_action_base::process_fire_position(bool const& change_sight)
{
    VERIFY(object().movement().current_params().cover_fire_position());

    Fvector const& position = *object().movement().current_params().cover_fire_position();
    if (!object().movement().in_current_loophole_fov(position))
    {
        object().sight().setup(CSightAction(SightManager::eSightTypeDirection,
            nearest_loophole_direction(*object().movement().current_params().cover_fire_position()), true));

        return;
    }

    object().sight().setup(CSightAction(
        SightManager::eSightTypePosition, *object().movement().current_params().cover_fire_position(), true));
    object().sight().update();

    if (!change_sight)
        return;

    object().sight().Exec_Look(0.f);
}

void loophole_action_base::process_fire_object(bool const& change_sight)
{
    VERIFY(object().movement().current_params().cover_fire_object());

    CGameObject const* fire_object = object().movement().current_params().cover_fire_object();
    const Fvector fire_position = fire_object_position(object(), *fire_object);
    if (object().movement().in_current_loophole_fov(fire_position))
    {
        CEntityAlive const* enemy = object().memory().enemy().selected();
        if (enemy && enemy == fire_object && !object().memory().visual().visible_now(enemy))
            object().sight().setup(
                CSightAction(SightManager::eSightTypePosition, unseen_enemy_point(object(), *enemy), true));
        else
            object().sight().setup(CSightAction(fire_object, true, true));
        object().sight().update();

        if (!change_sight)
            return;

        object().sight().Exec_Look(0.f);
        return;
    }

    object().sight().setup(
        CSightAction(SightManager::eSightTypeDirection, nearest_loophole_direction(fire_position), true));

    object().sight().update();

    if (!change_sight)
        return;

    object().sight().Exec_Look(0.f);

}

void loophole_action_base::process_default(bool const& change_sight)
{
    [[maybe_unused]] stalker_movement_manager_smart_cover& movement = object().movement();

    VERIFY(movement.current_params().cover());
    VERIFY(movement.current_params().cover_loophole());

    object().sight().setup(CSightAction(SightManager::eSightTypeAnimationDirection, true, false));
    object().sight().update();

    if (!change_sight)
        return;

    object().sight().Exec_Look(0.f);

    if (object().movement().current_params().cover() != object().movement().target_params().cover())
        return;

    if (object().movement().target_params().cover_loophole())
        return;

}

bool loophole_action_base::enemy_in_fov() const
{
    CEntityAlive const* enemy = object().memory().enemy().selected();
    if (!enemy)
        return (false);

    if (!object().movement().in_current_loophole_fov(DaAi::Know::known_position(object(), *enemy)))
        return (false);

    return (true);
}

bool loophole_action_base::process_enemy(bool const& change_sight)
{
    CEntityAlive const* enemy = object().memory().enemy().selected();
    VERIFY(enemy);

    if (enemy_in_fov())
    {
        if (object().memory().visual().visible_now(enemy))
            object().sight().setup(CSightAction(enemy, true, true));
        else
            object().sight().setup(
                CSightAction(SightManager::eSightTypePosition, unseen_enemy_point(object(), *enemy), true));

        object().sight().update();
        if (!change_sight)
            return (true);

        object().sight().Exec_Look(0.f);
        return (true);
    }

    object().sight().setup(
        CSightAction(SightManager::eSightTypeDirection,
            nearest_loophole_direction(DaAi::Know::known_position(object(), *enemy)), true));
    object().sight().update();

    if (!change_sight)
        return (true);

    object().sight().Exec_Look(0.f);
    return (true);
}

bool loophole_action_base::setup_sight(bool const& change_sight)
{
    if (object().movement().current_params().cover_fire_position())
    {
        process_fire_position(change_sight);
        return (true);
    }

    if (object().movement().current_params().cover_fire_object())
    {
        process_fire_object(change_sight);
        return (true);
    }

    if (!object().memory().enemy().selected())
    {
        process_default(change_sight);
        return (true);
    }

    return (process_enemy(change_sight));
}

//////////////////////////////////////////////////////////////////////////
// loophole_action
//////////////////////////////////////////////////////////////////////////

loophole_action::loophole_action(CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name), m_action_id(action_name)
{
}

void loophole_action::initialize()
{
    inherited::initialize();

    LPCSTR animation_id = "idle";
    smart_cover::loophole const& loophole = *object().movement().current_params().cover_loophole();
    m_animation = random_animation(loophole.action_animations(m_action_id, animation_id));
    if (!m_animation)
        Msg("! smart cover [%s], loophole [%s] has no animations [%s] of the action [%s]",
            object().movement().current_params().cover_id().c_str(), loophole.id().c_str(), animation_id,
            m_action_id.c_str());
}

void loophole_action::execute() { inherited::execute(); }
void loophole_action::finalize() { inherited::finalize(); }
void loophole_action::select_animation(shared_str& result) { result = m_animation; }
void loophole_action::on_animation_end() {}
//////////////////////////////////////////////////////////////////////////
// loophole_action_no_sight
//////////////////////////////////////////////////////////////////////////

loophole_action_no_sight::loophole_action_no_sight(CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name)
{
}

void loophole_action_no_sight::initialize()
{
    inherited::initialize();

    object().sight().setup(CSightAction(SightManager::eSightTypeAnimationDirection, true, false));
}

void loophole_action_no_sight::finalize() { inherited::finalize(); }
//////////////////////////////////////////////////////////////////////////
// loophole_reload
//////////////////////////////////////////////////////////////////////////

loophole_reload::loophole_reload(CAI_Stalker* object, LPCSTR action_name) : inherited(object, action_name) {}
void loophole_reload::select_animation(shared_str& result)
{
    inherited::select_animation(result);
    object().set_goal(eObjectActionAimForceFull1, object().best_weapon());
}

//////////////////////////////////////////////////////////////////////////
// transition
//////////////////////////////////////////////////////////////////////////

transition::transition(CAI_Stalker* object, LPCSTR action_name, LPCSTR action_from, LPCSTR action_to,
    StalkerDecisionSpace::EWorldProperties state_from, StalkerDecisionSpace::EWorldProperties state_to,
    animation_planner* planner)
    : inherited(object, action_name), m_action_from(action_from), m_action_to(action_to), m_state_from(state_from),
    m_state_to(state_to), m_planner(planner)
{
}

void transition::initialize()
{
    inherited::initialize();

    smart_cover::loophole const& loophole = *object().movement().current_params().cover_loophole();
    m_animation = random_animation(loophole.transition_animations(m_action_from, m_action_to));
    if (!m_animation)
        Msg("! smart cover [%s], loophole [%s] has no transition [%s] -> [%s]",
            object().movement().current_params().cover_id().c_str(), loophole.id().c_str(), m_action_from.c_str(),
            m_action_to.c_str());
}

void transition::finalize() { inherited::finalize(); }
void transition::select_animation(shared_str& result) { result = m_animation; }
void transition::on_animation_end()
{
    m_planner->m_storage.set_property(m_state_from, false);
    m_planner->m_storage.set_property(m_state_to, true);

    m_planner->last_transition_time(Device.dwTimeGlobal);
}

//////////////////////////////////////////////////////////////////////////
// loophole_lookout
//////////////////////////////////////////////////////////////////////////

loophole_lookout::loophole_lookout(CAI_Stalker* object, LPCSTR action_name) : inherited(object, action_name) {}
void loophole_lookout::initialize()
{
    inherited::initialize();

    object().sight().bone_aiming(m_animation, CSightManager::animation_frame_start, CSightManager::aiming_head);
}

void loophole_lookout::execute()
{
    inherited::execute();

    setup_sight(false);
}

void loophole_lookout::finalize()
{
    object().sight().bone_aiming();

    inherited::finalize();
}

//////////////////////////////////////////////////////////////////////////
// loophole_fire
//////////////////////////////////////////////////////////////////////////

loophole_fire::loophole_fire(CAI_Stalker* object, LPCSTR action_name) : inherited(object, action_name) {}
void loophole_fire::initialize()
{
    inherited::initialize();

    m_firing = true;

    object().sight().bone_aiming(m_animation, CSightManager::animation_frame_start, CSightManager::aiming_weapon);
}

void loophole_fire::execute()
{
    inherited::execute();

    LPCSTR animation_id = "idle";
    if (object().sight().current_action().target_reached() && m_firing &&
        (!object().movement().check_can_kill_enemy() || object().fire_make_sense()))
        animation_id = "shoot";
    else
        m_firing = false;

    m_animation = random_animation(
        object().movement().current_params().cover_loophole()->action_animations(m_action_id, animation_id));

    setup_sight(false);
}

void loophole_fire::finalize()
{
    object().sight().bone_aiming();

    inherited::finalize();
}

void loophole_fire::select_animation(shared_str& result) { inherited::select_animation(result); }
void loophole_fire::on_animation_end()
{
    inherited::on_animation_end();

    m_firing = !m_firing;
}

void loophole_fire::on_mark()
{
    CWeapon* best_weapon = smart_cast<CWeapon*>(object().best_weapon());
    if (!best_weapon)
        return;

    u32 const magazine_size = best_weapon->GetAmmoMagSize();
    //	Msg							( "started firing: %d", magazine_size );
    object().set_goal(eObjectActionFireNoReload, object().best_weapon(), magazine_size, magazine_size);
}

void loophole_fire::on_no_mark()
{
    VERIFY(object().movement().current_params().cover());
    if (!object().movement().current_params().cover()->can_fire())
        return;

    object().set_goal(eObjectActionIdle, object().best_weapon(), g_smart_cover->idle_rounds.x,
        g_smart_cover->idle_rounds.y);
}

//////////////////////////////////////////////////////////////////////////
// idle_2_fire_transition
//////////////////////////////////////////////////////////////////////////

idle_2_fire_transition::idle_2_fire_transition(CAI_Stalker* object, LPCSTR action_name, LPCSTR action_from,
    LPCSTR action_to, StalkerDecisionSpace::EWorldProperties state_from,
    StalkerDecisionSpace::EWorldProperties state_to, animation_planner* planner, bool const& use_weapon)
    : inherited(object, action_name, action_from, action_to, state_from, state_to, planner)
{
}

void idle_2_fire_transition::initialize()
{
    inherited::initialize();

    object().animation().weigh_bone_turns(poses::LayerWeight::RisesWithMotion);
    object().sight().bone_aiming(m_animation, CSightManager::animation_frame_end, CSightManager::aiming_weapon);
    setup_sight(true);
}

void idle_2_fire_transition::finalize()
{
    object().sight().bone_aiming();
    object().animation().weigh_bone_turns(poses::LayerWeight::Constant);

    inherited::finalize();
}

//////////////////////////////////////////////////////////////////////////
// fire_2_idle_transition
//////////////////////////////////////////////////////////////////////////

fire_2_idle_transition::fire_2_idle_transition(CAI_Stalker* object, LPCSTR action_name, LPCSTR action_from,
    LPCSTR action_to, StalkerDecisionSpace::EWorldProperties state_from,
    StalkerDecisionSpace::EWorldProperties state_to, animation_planner* planner)
    : inherited(object, action_name, action_from, action_to, state_from, state_to, planner)
{
}

void fire_2_idle_transition::initialize()
{
    inherited::initialize();

    object().animation().weigh_bone_turns(poses::LayerWeight::FallsWithMotion);
    object().sight().bone_aiming(m_animation, CSightManager::animation_frame_start, CSightManager::aiming_weapon);
    setup_sight(true);
    object().sight().enable(false);
}

void fire_2_idle_transition::finalize()
{
    object().sight().bone_aiming();
    object().animation().weigh_bone_turns(poses::LayerWeight::Constant);
    object().sight().enable(true);

    inherited::finalize();
}

//////////////////////////////////////////////////////////////////////////
// idle_2_lookout_transition
//////////////////////////////////////////////////////////////////////////

idle_2_lookout_transition::idle_2_lookout_transition(CAI_Stalker* object, LPCSTR action_name, LPCSTR action_from,
    LPCSTR action_to, StalkerDecisionSpace::EWorldProperties state_from,
    StalkerDecisionSpace::EWorldProperties state_to, animation_planner* planner)
    : inherited(object, action_name, action_from, action_to, state_from, state_to, planner)
{
}

void idle_2_lookout_transition::initialize()
{
    inherited::initialize();

    object().animation().weigh_bone_turns(poses::LayerWeight::RisesWithMotion);
    object().sight().bone_aiming(m_animation, CSightManager::animation_frame_end, CSightManager::aiming_head);
    setup_sight(true);
}

void idle_2_lookout_transition::finalize()
{
    object().sight().bone_aiming();
    object().animation().weigh_bone_turns(poses::LayerWeight::Constant);

    inherited::finalize();
}

//////////////////////////////////////////////////////////////////////////
// lookout_2_idle_transition
//////////////////////////////////////////////////////////////////////////

lookout_2_idle_transition::lookout_2_idle_transition(CAI_Stalker* object, LPCSTR action_name, LPCSTR action_from,
    LPCSTR action_to, StalkerDecisionSpace::EWorldProperties state_from,
    StalkerDecisionSpace::EWorldProperties state_to, animation_planner* planner)
    : inherited(object, action_name, action_from, action_to, state_from, state_to, planner)
{
}

void lookout_2_idle_transition::initialize()
{
    inherited::initialize();

    object().animation().weigh_bone_turns(poses::LayerWeight::FallsWithMotion);
    object().sight().bone_aiming(m_animation, CSightManager::animation_frame_start, CSightManager::aiming_head);
    setup_sight(true);
    object().sight().enable(false);
}

void lookout_2_idle_transition::finalize()
{
    object().sight().bone_aiming();
    object().animation().weigh_bone_turns(poses::LayerWeight::Constant);
    object().sight().enable(true);

    inherited::finalize();
}
} // namespace smart_cover
