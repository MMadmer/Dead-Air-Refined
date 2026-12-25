////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_movement_manager_smart_cover.cpp
//	Created 	: 27.12.2003
//	Modified	: 13.02.2008
//	Author		: Dmitriy Iassenev
//	Description : stalker movement manager class with smart covers
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "creature/stalker_movement_manager_smart_cover.h"
#include "base/movement_manager_space.h"
#include "creature/smart_cover_animation_selector.h"
#include "creature/smart_cover_planner_target_selector.h"
#include "creature/smart_cover_loophole.h"
#include "creature/smart_cover.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "creature/sight_manager.h"
#include "creature/stalker_animation_manager.h"
#include "creature/stalker_movement_params.h"
#include "level/level_path_manager.h"
#include "creature/detail_path_manager.h"
#include "object/CharacterPhysicsSupport.h"
#include "item/Inventory.h"
#include "creature/action_planner.h"
#include "base/ai_monster_space.h"
#include "base/ai_space.h"
#include "base/detail_path_manager_space.h"
#include "object/Entity.h"
#include "object/GameObject.h"
#include "item/inventory_item.h"
#include "item/InventoryOwner.h"
#include "creature/movement_manager.h"
#include "creature/object_handler.h"
#include "level/restricted_object.h"
#include "creature/setup_manager.h"
#include "creature/sight_action.h"
#include "base/sight_manager_space.h"
#include "creature/smart_cover_animation_planner.h"
#include "creature/smart_cover_description.h"
#include "creature/smart_cover_transition_animation_inline.hpp"
#include "creature/stalker_animation_pair.h"
#include "base/stalker_decision_space.h"
#include "base/inventory_space.h"

namespace smart_cover
{
shared_str transform_vertex(shared_str const& vertex_id, bool const& in);
} // namespace smart_cover

stalker_movement_manager_smart_cover::stalker_movement_manager_smart_cover(CAI_Stalker* object) : inherited(object)
{
    m_target.construct(this);
    m_target_selector = xr_new<target_selector_type>();
}

stalker_movement_manager_smart_cover::~stalker_movement_manager_smart_cover()
{
    xr_delete(m_animation_selector);
    xr_delete(m_target_selector);
}

void stalker_movement_manager_smart_cover::reinit()
{
    inherited::reinit();

    if (m_animation_selector)
    {
        m_animation_selector->~animation_selector_type();
        new (m_animation_selector) animation_selector_type(&object());
    }
    else
    {
        m_animation_selector = xr_new<animation_selector_type>(&object());
        m_animation_selector->setup(&object(), m_property_storage);
    }

    m_target.construct(this);
}

void stalker_movement_manager_smart_cover::update(u32 time_delta)
{
    if (object().getDestroy())
        return;

    VERIFY(object().g_Alive());
    VERIFY(!current_params().cover() || current_params().cover_loophole());

    if (!m_current.cover())
    {
        if (!target_loophole_known())
        {
            inherited::update(time_delta);
            return;
        }

        enter_smart_cover(time_delta);
        return;
    }

    if (m_non_animated_loophole_change)
        non_animated_change_loophole();

    if (!m_current.cover())
    {
        inherited::update(time_delta);
        return;
    }

    VERIFY(m_current.cover_loophole());
    if (m_target.cover() && (m_current.cover_loophole() == m_target.cover_loophole()))
    {
        m_current.cover_fire_object(m_target.cover_fire_object());
        m_current.cover_fire_position(m_target.cover_fire_position());
    }

    m_target_selector->update();
}

void stalker_movement_manager_smart_cover::enter_smart_cover()
{
    smart_cover::loophole const& target_loophole = *m_target.cover_loophole();
    smart_cover::loophole const& loophole =
        target_loophole.enterable() ? target_loophole : nearest_enterable_loophole();

    bind_global_selector();

    if (!m_current.cover() && (m_enter_cover_id != "") &&
        ((m_target.cover_id() != m_enter_cover_id) || (m_target.cover_loophole_id() != m_enter_loophole_id)))
    {
#ifdef DEBUG
        Msg("setting up cover: %s (%s)", m_enter_cover_id.c_str(), m_enter_cover_id.c_str());
#endif // #ifdef DEBUG
        m_current.cover_id(m_enter_cover_id);
        m_current.cover_loophole_id(m_enter_loophole_id);
    }
    else
    {
        go_next_loophole();
        VERIFY(m_current.cover_id()._get() == m_target.cover_id()._get());
        if (&loophole == m_target.cover_loophole())
        {
            m_current.cover_fire_object(m_target.cover_fire_object());
            m_current.cover_fire_position(m_target.cover_fire_position());
        }
    }

    // They name the cover of this entry only: a later entry without an animation took them for its own and the NPC
    // played the old loophole at the new place.
    m_enter_cover_id = "";
    m_enter_loophole_id = "";

    m_animation_selector->initialize();
}

MotionID stalker_movement_manager_smart_cover::select_animation(bool& animation_movement_controller)
{
    if (!object().g_Alive())
        return (MotionID());

    animation_movement_controller = true;
    VERIFY(m_entering_smart_cover_with_animation);
    return (m_enter_animation);
}

void stalker_movement_manager_smart_cover::on_animation_end()
{
    VERIFY(m_entering_smart_cover_with_animation);
    VERIFY(!m_current.cover());
    m_entering_smart_cover_with_animation = false;

    if (!target_loophole_known())
    {
        m_enter_cover_id = "";
        m_enter_loophole_id = "";
        if (!m_current.cover())
            unbind_global_selector();

        return;
    }

    enter_smart_cover();
}

extern float g_smart_cover_animation_speed_factor;

void stalker_movement_manager_smart_cover::modify_animation(CBlend* blend)
{
    if (!blend)
        return;

    CMotionDef* motion_def = smart_cast<IKinematicsAnimated*>(object().Visual())->LL_GetMotionDef(blend->motionID);
    VERIFY(motion_def);
    blend->speed = motion_def->Speed() * g_smart_cover_animation_speed_factor;
}

bool show_restrictions(CRestrictedObject* object);

void stalker_movement_manager_smart_cover::reach_enter_location(u32 const& time_delta)
{
    m_current.m_path_type = MovementManager::ePathTypeLevelPath;
    m_current.m_detail_path_type = DetailPathManager::eDetailPathTypeSmooth;

    m_current.m_mental_state = m_target.m_mental_state;
    m_current.m_body_state = m_target.m_body_state;
    m_current.m_movement_type = m_target.m_movement_type;

    VERIFY(m_target.cover());

    smart_cover::loophole const& target_loophole = *m_target.cover_loophole();
    smart_cover::loophole const& loophole =
        target_loophole.enterable() ? target_loophole : nearest_enterable_loophole();

    animation_action const* const entry = selected_transition_animation();
    Fvector position =
        entry ? m_target.cover()->position(entry->position()) : m_target.cover()->fov_position(loophole);

    u32 level_vertex_id = ai().level_graph().vertex(u32(-1), position);
    if (!accessible(level_vertex_id) || !accessible(position))
    {
        if (!ai().level_graph().inside(level_vertex_id, position))
            position = ai().level_graph().vertex_position(level_vertex_id);
        else
            position.y = ai().level_graph().vertex_plane_y(level_vertex_id, position.x, position.z);

        if (!restrictions().accessible(position))
        {
            level_vertex_id = restrictions().accessible_nearest(Fvector().set(position), position);
            VERIFY(restrictions().accessible(level_vertex_id));
            VERIFY(restrictions().accessible(position));
        }
        else
        {
            if (!restrictions().accessible(level_vertex_id))
            {
                level_vertex_id =
                    restrictions().accessible_nearest(ai().level_graph().vertex_position(level_vertex_id), position);
                VERIFY(restrictions().accessible(level_vertex_id));
                VERIFY(restrictions().accessible(position));
            }
        }

        VERIFY(ai().level_graph().inside(level_vertex_id, position));

        VERIFY2(restrictions().accessible(level_vertex_id) || show_restrictions(&restrictions()), object().cName().c_str());
        CMovementManager::set_level_dest_vertex(level_vertex_id);

        VERIFY2(restrictions().accessible(position) || show_restrictions(&restrictions()), object().cName().c_str());
        m_current.desired_position(&position);
    }
    else
    {
        CMovementManager::set_level_dest_vertex(level_vertex_id);
        m_current.desired_position(&position);
    }

    Fvector direction = m_target.cover()->enter_direction(loophole);
    m_current.desired_direction(&direction);

    if (target_approached(m_apply_loophole_direction_distance))
        object().sight().setup(CSightAction(SightManager::eSightTypeDirection, direction, true));

    inherited::update(m_current);

    if (!path_completed())
        return;

    if (!object().sight().current_action().target_reached())
        return;

    if (target_params().cover()->can_fire())
    {
        CInventoryItem const* const inventory_item = object().inventory().ActiveItem();
        if (!inventory_item)
        {
            if (!object().CObjectHandler::goal_reached())
                return;

            object().set_goal(MonsterSpace::eObjectActionIdle, object().best_weapon());
            return;
        }

        if (inventory_item->BaseSlot() != INV_SLOT_3)
        {
            if (!object().CObjectHandler::goal_reached())
                return;

            object().set_goal(MonsterSpace::eObjectActionIdle, object().best_weapon());
            return;
        }
    }

    object().animation().global().target_matrix(position, direction);

    if (!entry || !entry->has_animation())
    {
        enter_smart_cover();
        return;
    }

    object().sight().setup(CSightAction(SightManager::eSightTypeAnimationDirection, true, false));

    on_smart_cover_enter();

    m_entering_smart_cover_with_animation = true;

    m_enter_cover_id = m_target.cover_id();
    m_enter_loophole_id = m_target.cover_loophole_id();
    VERIFY(m_enter_cover_id != "");
    VERIFY(m_enter_loophole_id != "");

    m_enter_animation = smart_cast<IKinematicsAnimated*>(object().Visual())->ID_Cycle(entry->animation_id());

    CStalkerAnimationManager& animation = object().animation();

    animation.global_selector(
        MakeDelegate<&stalker_movement_manager_smart_cover::select_animation>(this));
    animation.global_callback(
        MakeDelegate<&stalker_movement_manager_smart_cover::on_animation_end>(this));
#ifdef DEBUG
    animation.global_modifier(
        MakeDelegate<&stalker_movement_manager_smart_cover::modify_animation>(this));
#endif // #ifdef DEBUG
}

void stalker_movement_manager_smart_cover::enter_smart_cover(u32 const& time_delta)
{
    VERIFY(!m_current.cover());

    if (m_entering_smart_cover_with_animation)
        return;

    reach_enter_location(time_delta);
}

void stalker_movement_manager_smart_cover::on_smart_cover_enter()
{
    VERIFY(object().character_physics_support());
    object().character_physics_support()->set_use_hit_anims(false);
}

void stalker_movement_manager_smart_cover::on_smart_cover_exit()
{
    VERIFY(!m_current.cover());

    VERIFY(object().character_physics_support());
    object().character_physics_support()->set_use_hit_anims(true);

    m_current_transition = nullptr;
    m_current_transition_animation = nullptr;
    m_non_animated_loophole_change = false;
    m_animation_selector->finalize();
    unbind_global_selector();
#ifdef DEBUG
    Msg("exiting from cover: %s", m_current.cover_id().c_str());
#endif // #ifdef DEBUG
    m_current.cover_id("");
    inherited::update(m_current);
}

bool stalker_movement_manager_smart_cover::target_approached(float const& distance) const
{
    if (!actual())
        return (false);

    if (!detail().actual())
        return (false);

    return (detail().distance_to_target() < distance);
}

std::optional<float> stalker_movement_manager_smart_cover::loophole_path(smart_cover::cover const& cover,
    shared_str const& source_raw, shared_str const& target_raw, LoopholePath& path) const
{
    shared_str source = smart_cover::transform_vertex(source_raw, true);
    shared_str target = smart_cover::transform_vertex(target_raw, false);

    path.clear();
    if (source._get() == target._get())
    {
        path.push_back(source);
        return (0.f);
    }

    auto const& transitions = cover.get_description()->transitions();
    if (!transitions.vertex(source))
        return (std::nullopt);

    // XXX: casting u32(-1) to _dist_type, this may be safe,
    // but we may want to recheck that
    using CBaseParameters = GraphEngineSpace::CBaseParameters;
    CBaseParameters parameters(_dist_type(u32(-1)), u32(-1), u32(-1));
    if (!ai().graph_engine().search(transitions, source, target, &path, parameters))
        return (std::nullopt);

    return (ai().graph_engine().string_algorithm().data_storage().get_best().g());
}

bool stalker_movement_manager_smart_cover::exit_transition()
{
    VERIFY(m_current.cover());

    try_actualize_path();

    return (m_path.size() > 1 && m_path[1]._get() == smart_cover::transform_vertex("", false)._get());
}

void stalker_movement_manager_smart_cover::bind_global_selector()
{
    CStalkerAnimationManager& animation = object().animation();

    animation.global_selector(MakeDelegate<&smart_cover::animation_selector::select_animation>(&animation_selector()));
    animation.global_callback(MakeDelegate<&smart_cover::animation_selector::on_animation_end>(&animation_selector()));
#ifdef DEBUG
    animation.global_modifier(MakeDelegate<&smart_cover::animation_selector::modify_animation>(&animation_selector()));
#endif // #ifdef DEBUG

    if (!m_current.cover())
        return;

    Fvector position = m_current.cover()->fov_position(*m_current.cover_loophole());
    Fvector direction = m_current.cover()->enter_direction(*m_current.cover_loophole());
    object().animation().global().target_matrix(position, direction);
}

void stalker_movement_manager_smart_cover::unbind_global_selector()
{
    CStalkerAnimationManager& animation = object().animation();

    animation.global_selector(CStalkerAnimationManager::AnimationSelector());
    animation.global_callback(CStalkerAnimationManager::AnimationCallback());
#ifdef DEBUG
    animation.global_modifier(CStalkerAnimationManager::AnimationModifier());
#endif // #ifdef DEBUG

    object().animation().global().target_matrix();
}

stalker_movement_manager_smart_cover::transition_action const*
stalker_movement_manager_smart_cover::current_transition()
{
#ifdef DEBUG
    Msg("m_current_transition guard: [%s][%s] -> [%s][%s], [%d]",
        m_current.cover() ? m_current.cover()->id().c_str() : "<world>",
        m_current.cover() ? m_current.cover_loophole()->id().c_str() : "<no loophole>",
        m_target.cover() ? m_target.cover()->id().c_str() : "<world>",
        m_target.cover() ? m_target.cover_loophole()->id().c_str() : "<no loophole>", m_path.size());
#endif // #ifdef DEBUG

    VERIFY((m_current.cover() != m_target.cover()) || !m_current.cover() ||
        (m_current.cover_loophole() != m_target.cover_loophole()));

    try_actualize_path();

    return (m_current_transition);
}

stalker_movement_manager_smart_cover::animation_action const*
stalker_movement_manager_smart_cover::selected_transition_animation()
{
    current_transition();
    return (m_current_transition_animation);
}

bool stalker_movement_manager_smart_cover::next_step_animated()
{
    animation_action const* const animation = selected_transition_animation();
    return (animation && animation->has_animation());
}

bool stalker_movement_manager_smart_cover::target_loophole_known() const
{
    return (m_target.cover() && m_target.cover_loophole());
}

void stalker_movement_manager_smart_cover::cleanup_after_animation_selector()
{
    level_path().make_inactual();
    detail().make_inactual();
}

void stalker_movement_manager_smart_cover::target_selector(CScriptCallbackEx<void> const& callback)
{
    VERIFY(m_target_selector);
    m_target_selector->callback(callback);
}

void stalker_movement_manager_smart_cover::target_idle()
{

    m_target_selector->object().target(StalkerDecisionSpace::eWorldPropertyLoopholeIdle);
}

void stalker_movement_manager_smart_cover::target_lookout()
{

    m_target_selector->object().target(StalkerDecisionSpace::eWorldPropertyLookedOut);
}

void stalker_movement_manager_smart_cover::target_fire()
{

    m_target_selector->object().target(StalkerDecisionSpace::eWorldPropertyLoopholeFire);
}

void stalker_movement_manager_smart_cover::target_fire_no_lookout()
{

    m_target_selector->object().target(StalkerDecisionSpace::eWorldPropertyLoopholeFireNoLookout);
}

void stalker_movement_manager_smart_cover::target_default(bool const& value)
{

    m_default_behaviour = value;
}

bool stalker_movement_manager_smart_cover::default_behaviour() const
{
    VERIFY(m_current.cover());
    VERIFY(m_current.cover_loophole());

    VERIFY(m_target_selector);
    if (m_target_selector->callback())
        return (m_default_behaviour);

    if (m_current.cover_fire_object())
        return (true);

    if (m_current.cover_fire_position())
        return (true);

    return (false);
}

bool stalker_movement_manager_smart_cover::in_smart_cover() const
{
    if (current_params().cover())
        return (true);

    if (entering_smart_cover_with_animation())
        return (true);

    return (false);
}
