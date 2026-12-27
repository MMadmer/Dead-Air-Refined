// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a monster does by its kind: its moves, its answers to events, its habits and its parts.
#include "StdAfx.h"

#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/ai_monster_squad.h"
#include "creature/ai/monsters/ai_monster_squad_manager.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/creature_kind.h"
#include "creature/ai/monsters/monster_brain.h"
#include "base/ai/monsters/monster_velocity_space.h"
#include "player/Actor.h"
#include "creature/sound_player.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/control_com_defs.h"
#include "creature/ai/monsters/control_manager_custom.h"
#include "creature/ai/monsters/creature_moves.h"
#include "creature/ai/monsters/creature_part.h"
#include "creature/ai/monsters/creature_traits.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "creature/ai/monsters/state.h"
#include "creature/ai/monsters/state_defs.h"
#include "Common/world/BodyFrame.h"
#include "object/creature_drive.h"
#include "creature/CustomMonster.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"

namespace
{
constexpr float jump_of_actor = 0.8f; // m, a jumping player is higher by so much
constexpr float shortest_repath = 100.f; // ms
} // namespace

std::span<const CreatureDrives::Kind* const> CBaseMonster::drive_kinds() const { return kind().traits.drives; }

bool CBaseMonster::use_center_to_aim() const { return kind().traits.aimed_at_centre; }

EAction CBaseMonster::CustomVelocityIndex2Action(u32 velocity_index) const
{
    const bool of_jump = velocity_index == MonsterMovement::eVelocityParameterJumpPrepare ||
        velocity_index == MonsterMovement::eVelocityParameterJumpGround;
    return of_jump && kind().moves.jump.runs_on ? ACT_RUN : ACT_STAND_IDLE;
}

u32 CBaseMonster::get_attack_rebuild_time()
{
    const float dist = EnemyMan.known_position().distance_to(Position());
    return u32(shortest_repath) + u32(kind().traits.repath * dist);
}

void CBaseMonster::on_enemy_at_hand()
{
    CMonsterSquad* const squad = kind().traits.guards_home ? monster_squad().get_squad(this) : nullptr;
    if (squad)
        squad->set_home_in_danger();
}

bool CBaseMonster::can_use_agressive_jump(const IGameObject* enemy) const
{
    float higher = kind().moves.jump.up_at;
    if (higher == flt_max)
        return false;
    if (enemy == Actor() && Actor()->is_jump())
        higher += jump_of_actor;
    return drive().frame().height(Fvector().sub(enemy->Position(), Position())) > higher;
}

bool CBaseMonster::check_start_conditions(ControlCom::EControlType type)
{
    if (type == ControlCom::eControlJump && kind().moves.jump.led)
    {
        const CEntityAlive* const enemy = EnemyMan.get_enemy();
        if (!enemy || !can_use_agressive_jump(enemy))
        {
            const CMonsterSquad* const squad = monster_squad().get_squad(this);
            if (squad && squad->GetLeader() != this)
                return false;
        }
    }

    if (!Brain->check_control_start_conditions(type))
        return false;

    if (type == ControlCom::eControlRotationJump)
    {
        const EMonsterState state = Brain->get_state_type();
        if (!is_state(state, eStateAttack_Run) && !is_state(state, eStateAttack_RunAttack))
            return false;
    }

    return std::ranges::all_of(m_parts, [type](const auto& part) { return part->may_start(type); });
}

void CBaseMonster::on_activate_control(ControlCom::EControlType type)
{
    if (type == ControlCom::eControlThreaten && kind().moves.threat.chance >= 0)
        sound().play(MonsterSound::eMonsterSoundThreaten);
    for (const auto& part : m_parts)
        part->on_start(type);
}

void CBaseMonster::on_threaten_execute()
{
    for (const auto& part : m_parts)
        part->on_threat();
}

void CBaseMonster::on_attack_on_run_hit()
{
    for (const auto& part : m_parts)
        part->on_run_hit();
}

bool CBaseMonster::can_be_seen() const
{
    return std::ranges::all_of(m_parts, [](const auto& part) { return part->seen(); });
}

bool CBaseMonster::need_shotmark() const
{
    return std::ranges::all_of(m_parts, [](const auto& part) { return part->shows_shots(); });
}

bool CBaseMonster::is_relation_enemy(const CEntityAlive* other) const
{
    return std::ranges::none_of(m_parts, [other](const auto& part) { return part->is_friend(*other); }) &&
        inherited::is_relation_enemy(other);
}

bool CBaseMonster::engages_enemy() const
{
    return EnemyMan.get_enemy() && std::ranges::all_of(m_parts, [](const auto& part) { return part->engages(); });
}

void CBaseMonster::renderable_Parts(SceneParts& parts)
{
    if (std::ranges::all_of(m_parts, [](const auto& part) { return part->drawn(); }))
        inherited::renderable_Parts(parts);
}

bool CBaseMonster::eyes_shut() const { return m_bSleep || inherited::eyes_shut(); }

void CBaseMonster::event_on_step()
{
    for (const auto& part : m_parts)
        part->on_step();
}

void CBaseMonster::jump(const Fvector& position, float factor)
{
    if (!kind().moves.jump.on_order || !com_man().get_jump_control())
        return;
    com_man().script_jump(position, factor);
    sound().play(MonsterSound::eMonsterSoundAggressive);
}

void CBaseMonster::HitEntityInJump(const CEntity* pEntity)
{
    const shared_str& flies = kind().moves.jump.fly;
    if (flies.empty())
        return;
    SAAParam& params = anim().AA_GetParams(flies.c_str());
    HitEntity(pEntity, params.hit_power, params.impulse, params.impulse_dir);
}

void CBaseMonster::CheckSpecParams(u32 spec_params)
{
    for (size_t i = 0; i < size_t(CreatureMoves::Event::Count); ++i)
    {
        const CreatureMoves::Reaction& reaction = kind().moves.reactions[i];
        const u32 asked = CreatureMoves::asked_by(CreatureMoves::Event(i));
        if (!anim().has(reaction.motion) || (spec_params & asked) != asked)
            continue;

        if (reaction.once)
            com_man().seq_run(anim().get_motion_id(reaction.motion));
        else
            anim().SetCurAnim(reaction.motion);
        if (reaction.last)
            return;
    }
}
