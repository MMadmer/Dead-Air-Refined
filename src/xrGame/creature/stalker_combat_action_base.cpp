////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_combat_action_base.cpp
//	Created 	: 25.03.2004
//  Modified 	: 12.01.2007
//	Author		: Dmitriy Iassenev
//	Description : Stalker base combat action
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "creature/stalker_combat_action_base.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "creature/ai/stalker/ai_stalker_impl.h"
#include "object/GameObject.h"
#include "creature/sound_player.h"
#include "base/ai/stalker/ai_stalker_space.h"
#include "creature/memory_manager.h"
#include "creature/enemy_manager.h"
#include "creature/stalker_movement_manager_smart_cover.h"
#include "creature/object_handler.h"
#include "creature/agent_manager.h"
#include "creature/agent_member_manager.h"
#include "creature/agent_enemy_manager.h"
#include "item/inventory_item.h"
#include "creature/smart_cover.h"
#include "creature/da_ai_knowledge.h"
#include "creature/da_ai_tactics.h"
#include "base/ai_monster_space.h"
#include "creature/cover_point.h"
#include "creature/CustomMonster.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "creature/stalker_movement_manager_base.h"
#include "creature/stalker_movement_params.h"
#include "creature/sight_manager.h"
#include "base/ai_space.h"
#include "base/detail_path_manager_space.h"
#include "base/movement_manager_space.h"
#include "creature/movement_manager.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "xrAICore/Navigation/level_graph.h"

using namespace StalkerSpace;

const float start_fire_angle_difference = PI_DIV_8;

namespace
{
// A step from here, on ground he may stand on, from where a round gets past what is right before him.
bool place_to_fire_from(const CAI_Stalker& npc, const Fvector& target, Fvector& place, u32& vertex)
{
    const CLevelGraph& graph = ai().level_graph();
    const Fvector& here = npc.Position();
    const u32 from = npc.ai_location().level_vertex_id();
    if (!graph.valid_vertex_id(from) || !graph.inside(from, here))
        return false;
    Fvector ahead = Fvector().sub(target, here);
    ahead.y = 0.f;
    const float distance = ahead.magnitude();
    constexpr float past = 2.5f, least = 1.f; // metres
    if (distance < least)
        return false;
    ahead.div(distance);

    struct Step
    {
        float aside, back;
    };
    static constexpr Step steps[]{{.8f, 0.f}, {-.8f, 0.f}, {1.4f, 0.f}, {-1.4f, 0.f}, {.8f, .8f}, {-.8f, .8f}, {0.f, 1.f}};
    const float muzzle = npc.eye_matrix.c.y - here.y - .2f;
    for (const Step& step : steps)
    {
        place.mad(here, Fvector().set(ahead.z, 0.f, -ahead.x), step.aside).mad(ahead, -step.back);
        vertex = graph.check_position_in_direction(from, here, place);
        if (!graph.valid_vertex_id(vertex) || !npc.movement().accessible(vertex))
            continue;
        place.y = graph.vertex_plane_y(vertex, place.x, place.z);
        if (!npc.movement().accessible(place))
            continue;
        const Fvector chest = Fvector().set(place).add(Fvector().set(0.f, muzzle, 0.f));
        const Fvector way = Fvector().sub(target, chest);
        if (npc.sight().arms().free_way(chest, Fvector().mad(chest, way, past / _max(way.magnitude(), past))))
            return true;
    }
    return false;
}
} // namespace

CStalkerActionCombatBase::CStalkerActionCombatBase(CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name)
{
}

void CStalkerActionCombatBase::initialize()
{
    inherited::initialize();
    m_rises = m_steps = false;
    m_next_way = 0;
    object().sound().remove_active_sounds(u32(eStalkerSoundMaskNoHumming));
}

void CStalkerActionCombatBase::finalize()
{
    inherited::finalize();

    if (!object().g_Alive())
        return;

    object().sound().set_sound_mask(0);
}

bool CStalkerActionCombatBase::fire_make_sense() const { return (object().fire_make_sense()); }
void CStalkerActionCombatBase::fire()
{
    // Fire gate (F5, F6, doctrine): aimed fire at what the NPC sees and identified, suppression at its own last-seen
    // point, otherwise only aim; the angle test and the queue use the known position, never the target object.
    const CEntityAlive* enemy = object().memory().enemy().selected();
    if (!enemy)
        return;
    // An aimed command that waits for the reaction to run out or the head to turn: the gate checks it every frame, so
    // it goes the frame it may, not at this action's next update.
    const auto defer = [this, enemy]() {
        u32 min_queue_size, max_queue_size, min_queue_interval, max_queue_interval;
        select_queue_params(DaAi::Know::known_distance(object(), *enemy), min_queue_size, max_queue_size,
            min_queue_interval, max_queue_interval);
        const CInventoryItem* weapon = object().best_weapon();
        DaAi::Tactics::defer_fire(object(), *enemy, weapon ? &weapon->object() : nullptr, min_queue_size,
            max_queue_size, min_queue_interval, max_queue_interval, start_fire_angle_difference);
    };
    const DaAi::Tactics::FireMode mode = DaAi::Tactics::fire_mode(object(), enemy);
    if (mode == DaAi::Tactics::FireMode::none)
    {
        aim_ready();
        if (DaAi::Tactics::reaction_running(object(), *enemy))
            defer();
        return;
    }

    Fvector enemy_position = DaAi::Know::known_position(object(), *enemy);
    if (mode == DaAi::Tactics::FireMode::suppress)
        DaAi::Tactics::suppress_point(object(), enemy_position);
    constexpr float chest = 1.2f; // metres over the ground
    free_muzzle(Fvector().set(enemy_position).add(Fvector().set(0.f, chest, 0.f)));

    Fvector object_position = object().Position();
    Fvector direction = Fvector().sub(enemy_position, object_position);
    float yaw, pitch;
    direction.getHP(yaw, pitch);
    const MonsterSpace::SBoneRotation& current_angles = object().movement().head_orientation();
    if (angle_difference(-yaw, current_angles.current.yaw) > start_fire_angle_difference)
    {
        aim_ready();
        if (mode == DaAi::Tactics::FireMode::aimed)
            defer();
        return;
    }
    if (mode == DaAi::Tactics::FireMode::aimed)
        DaAi::Tactics::on_fire_decision(object());

    u32 min_queue_size, max_queue_size, min_queue_interval, max_queue_interval;
    float distance = enemy_position.distance_to(object_position);
    select_queue_params(distance, min_queue_size, max_queue_size, min_queue_interval, max_queue_interval);
    object().CObjectHandler::set_goal(eObjectActionFire1, object().best_weapon(), min_queue_size, max_queue_size,
        min_queue_interval, max_queue_interval);
}

void CStalkerActionCombatBase::free_muzzle(const Fvector& target)
{
    stalker_movement_manager_smart_cover& movement = object().movement();
    if (m_rises)
        movement.set_body_state(eBodyStateStand);
    if (m_steps && movement.path_completed())
    {
        movement.set_movement_type(eMovementTypeStand);
        m_steps = false;
    }

    constexpr u32 takes = 1500; // to rise or to step, before it shows whether that was enough
    if (!object().sight().arms().hindered() || Device.dwTimeGlobal < m_next_way)
        return;
    m_next_way = Device.dwTimeGlobal + takes;
    if (movement.target_body_state() != eBodyStateStand)
    {
        movement.set_body_state(eBodyStateStand);
        m_rises = true;
        return;
    }

    Fvector place;
    u32 vertex;
    if (movement.target_movement_type() != eMovementTypeStand || !place_to_fire_from(object(), target, place, vertex))
        return;
    movement.set_path_type(MovementManager::ePathTypeLevelPath);
    movement.set_detail_path_type(DetailPathManager::eDetailPathTypeSmooth);
    movement.set_level_dest_vertex(vertex);
    movement.set_desired_position(&place);
    movement.set_movement_type(eMovementTypeWalk);
    m_steps = true;
}

void CStalkerActionCombatBase::aim_ready()
{
    u32 min_queue_size, max_queue_size, min_queue_interval, max_queue_interval;
    float distance = DaAi::Know::known_distance(object(), *object().memory().enemy().selected());
    select_queue_params(distance, min_queue_size, max_queue_size, min_queue_interval, max_queue_interval);
    object().CObjectHandler::set_goal(eObjectActionAimReady1, object().best_weapon(), min_queue_size, max_queue_size,
        min_queue_interval, max_queue_interval);
}

void CStalkerActionCombatBase::aim_ready_force_full()
{
    u32 min_queue_size, max_queue_size, min_queue_interval, max_queue_interval;
    float distance = DaAi::Know::known_distance(object(), *object().memory().enemy().selected());
    select_queue_params(distance, min_queue_size, max_queue_size, min_queue_interval, max_queue_interval);
    object().CObjectHandler::set_goal(eObjectActionAimForceFull1, object().best_weapon(), min_queue_size,
        max_queue_size, min_queue_interval, max_queue_interval);
}

void CStalkerActionCombatBase::select_queue_params(const float& distance, u32& min_queue_size, u32& max_queue_size,
    u32& min_queue_interval, u32& max_queue_interval) const
{
    WeaponTypes weapon_type = WeaponTypes::Unknown;
    if (object().best_weapon())
        weapon_type = convert_weapon_type(object().best_weapon()->object().ef_weapon_type());

    switch (weapon_type)
    {
    case WeaponTypes::Pistol:
    {
        if (distance > object().pstl_queue_fire_dist_far())
        {
            min_queue_size = object().pstl_min_queue_size_far();
            max_queue_size = object().pstl_max_queue_size_far();
            min_queue_interval = object().pstl_min_queue_interval_far();
            max_queue_interval = object().pstl_max_queue_interval_far();
        }
        else if (distance > object().pstl_queue_fire_dist_med())
        {
            min_queue_size = object().pstl_min_queue_size_medium();
            max_queue_size = object().pstl_max_queue_size_medium();
            min_queue_interval = object().pstl_min_queue_interval_medium();
            max_queue_interval = object().pstl_max_queue_interval_medium();
        }
        else
        {
            min_queue_size = object().pstl_min_queue_size_close();
            max_queue_size = object().pstl_max_queue_size_close();
            min_queue_interval = object().pstl_min_queue_interval_close();
            max_queue_interval = object().pstl_max_queue_interval_close();
        }

        break;
    }
    case WeaponTypes::Shotgun:
    {
        if (distance > object().shtg_queue_fire_dist_far())
        {
            min_queue_size = object().shtg_min_queue_size_far();
            max_queue_size = object().shtg_max_queue_size_far();
            min_queue_interval = object().shtg_min_queue_interval_far();
            max_queue_interval = object().shtg_max_queue_interval_far();
        }
        else if (distance > object().shtg_queue_fire_dist_med())
        {
            min_queue_size = object().shtg_min_queue_size_medium();
            max_queue_size = object().shtg_max_queue_size_medium();
            min_queue_interval = object().shtg_min_queue_interval_medium();
            max_queue_interval = object().shtg_max_queue_interval_medium();
        }
        else
        {
            min_queue_size = object().shtg_min_queue_size_close();
            max_queue_size = object().shtg_max_queue_size_close();
            min_queue_interval = object().shtg_min_queue_interval_close();
            max_queue_interval = object().shtg_max_queue_interval_close();
        }

        break;
    }
    case WeaponTypes::SniperRifle:
    {
        if (distance > object().snp_queue_fire_dist_far())
        {
            min_queue_size = object().snp_min_queue_size_far();
            max_queue_size = object().snp_max_queue_size_far();
            min_queue_interval = object().snp_min_queue_interval_far();
            max_queue_interval = object().snp_max_queue_interval_far();
        }
        else if (distance > object().snp_queue_fire_dist_med())
        {
            min_queue_size = object().snp_min_queue_size_medium();
            max_queue_size = object().snp_max_queue_size_medium();
            min_queue_interval = object().snp_min_queue_interval_medium();
            max_queue_interval = object().snp_max_queue_interval_medium();
        }
        else
        {
            min_queue_size = object().snp_min_queue_size_close();
            max_queue_size = object().snp_max_queue_size_close();
            min_queue_interval = object().snp_min_queue_interval_close();
            max_queue_interval = object().snp_max_queue_interval_close();
        }

        break;
    }
    case WeaponTypes::SubmashineGun:
    case WeaponTypes::MashineGun:
    {
        if (distance > object().mchg_queue_fire_dist_far())
        {
            min_queue_size = object().mchg_min_queue_size_far();
            max_queue_size = object().mchg_max_queue_size_far();
            min_queue_interval = object().mchg_min_queue_interval_far();
            max_queue_interval = object().mchg_max_queue_interval_far();
        }
        else if (distance > object().mchg_queue_fire_dist_med())
        {
            min_queue_size = object().mchg_min_queue_size_medium();
            max_queue_size = object().mchg_max_queue_size_medium();
            min_queue_interval = object().mchg_min_queue_interval_medium();
            max_queue_interval = object().mchg_max_queue_interval_medium();
        }
        else
        {
            min_queue_size = object().mchg_min_queue_size_close();
            max_queue_size = object().mchg_max_queue_size_close();
            min_queue_interval = object().mchg_min_queue_interval_close();
            max_queue_interval = object().mchg_max_queue_interval_close();
        }

        break;
    }
    default:
    {
        if (distance > object().auto_queue_fire_dist_far())
        {
            min_queue_size = object().auto_min_queue_size_far();
            max_queue_size = object().auto_max_queue_size_far();
            min_queue_interval = object().auto_min_queue_interval_far();
            max_queue_interval = object().auto_max_queue_interval_far();
        }
        else if (distance > object().auto_queue_fire_dist_med())
        {
            min_queue_size = object().auto_min_queue_size_medium();
            max_queue_size = object().auto_max_queue_size_medium();
            min_queue_interval = object().auto_min_queue_interval_medium();
            max_queue_interval = object().auto_max_queue_interval_medium();
        }
        else
        {
            min_queue_size = object().auto_min_queue_size_close();
            max_queue_size = object().auto_max_queue_size_close();
            min_queue_interval = object().auto_min_queue_interval_close();
            max_queue_interval = object().auto_max_queue_interval_close();
        }
    }
    }
}

void CStalkerActionCombatBase::play_panic_sound(
    u32 max_start_time, u32 min_start_time, u32 max_stop_time, u32 min_stop_time, u32 id)
{
    object().sound().play(
        object().memory().enemy().selected()->human_being() ? eStalkerSoundPanicHuman : eStalkerSoundPanicMonster,
        max_start_time, min_start_time, max_stop_time, min_stop_time, id);
}

void CStalkerActionCombatBase::play_attack_sound(
    u32 max_start_time, u32 min_start_time, u32 max_stop_time, u32 min_stop_time, u32 id)
{
    if (!object().memory().enemy().selected()->human_being())
        return;

    if (!object().agent_manager().member().can_cry_noninfo_phrase())
        return;

    u32 sound_type = eStalkerSoundAttackNoAllies;

    if (object().agent_manager().member().combat_members().size() > 1)
    {
        if (object().agent_manager().enemy().several_enemies())
            sound_type = eStalkerSoundAttackAlliesSeveralEnemies;
        else
            sound_type = eStalkerSoundAttackAlliesSingleEnemy;
    }
    else
        sound_type = eStalkerSoundAttackNoAllies;

    object().sound().play(sound_type, max_start_time, min_start_time, max_stop_time, min_stop_time, id);
}

void CStalkerActionCombatBase::play_start_search_sound(
    u32 max_start_time, u32 min_start_time, u32 max_stop_time, u32 min_stop_time, u32 id)
{
    if (!object().agent_manager().member().can_cry_noninfo_phrase())
        return;

    bool search_with_allies = object().agent_manager().member().combat_members().size() > 1;

    object().sound().play(search_with_allies ? eStalkerSoundSearch1WithAllies : eStalkerSoundSearch1NoAllies,
        max_start_time, min_start_time, max_stop_time, min_stop_time, id);
}

void CStalkerActionCombatBase::play_enemy_lost_sound(
    u32 max_start_time, u32 min_start_time, u32 max_stop_time, u32 min_stop_time, u32 id)
{
    if (!object().agent_manager().member().can_cry_noninfo_phrase())
        return;

    bool search_with_allies = object().agent_manager().member().combat_members().size() > 1;

    object().sound().play(search_with_allies ? eStalkerSoundEnemyLostWithAllies : eStalkerSoundEnemyLostNoAllies,
        max_start_time, min_start_time, max_stop_time, min_stop_time, id);
}

void CStalkerActionCombatBase::setup_cover(CCoverPoint const& cover)
{
    if (cover.m_is_smart_cover)
    {
        object().movement().target_params().cover_id(static_cast<smart_cover::cover const&>(cover).id());
        return;
    }

    object().movement().set_level_dest_vertex(cover.level_vertex_id());
    object().movement().set_desired_position(&cover.position());
}
