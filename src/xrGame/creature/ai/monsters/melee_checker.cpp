#include "StdAfx.h"
#include "creature/ai/monsters/melee_checker.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_animation.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "object/CharacterPhysicsSupport.h"
#include "object/PHMovementControl.h"
#include "object/creature_drive.h"
#include "object/entity_alive.h"

#include <algorithm>

void CMeleeChecker::learn_reach()
{
    // Two bodies stand no nearer than this, and need not.
    constexpr float face_to_face = 1.f, person = .35f, spare = .1f; // m
    constexpr float in_reserve = .15f; // m between where a strike is sure to land and where it still does
    const Fbox& box = m_object->character_physics_support()->movement()->Box();
    const float own = std::min(box.vMax.x - box.vMin.x, box.vMax.z - box.vMin.z) / 2.f;

    const CControlAnimationBase& anim = m_object->anim();
    const StrikeJudge& strikes = m_object->control().animation().strikes();
    m_reach = flt_max;
    for (u32 index = 0; anim.has(eAnimAttack) && index < anim.get_animation_variants_count(eAnimAttack); ++index)
    {
        MotionID motion;
        float length{};
        if (anim.get_animation_info(eAnimAttack, index, motion, length))
            m_reach = std::min(m_reach, strikes.lands_within(motion));
    }
    m_touches = m_reach + in_reserve;
    m_reach = std::max({m_reach, face_to_face, own + person + spare});
}

// Whether it still comes nearer to one who is within the distance of the parameters and out of its reach.
void CMeleeChecker::follow(const CEntityAlive& enemy, const float distance)
{
    constexpr float nearer = .05f, away = .3f; // m
    constexpr u32 patience = 700; // ms
    const u32 now = Device.dwTimeGlobal;
    const bool begins = enemy.ID() != m_enemy || now - m_asked_time > patience || distance > m_nearest + away;
    m_asked_time = now;
    // While it strikes it does not try to come nearer.
    const bool strikes = !m_kept_off && m_object->anim().m_tAction == ACT_ATTACK;
    if (begins || strikes || distance < m_nearest - nearer || distance <= m_reach || distance >= m_current_min_distance)
    {
        m_enemy = enemy.ID();
        m_nearest = distance;
        m_nearer_time = now;
    }
    m_kept_off = now - m_nearer_time > patience;
}

float CMeleeChecker::distance_to_enemy(const CEntityAlive* enemy)
{
    const Fvector way = Fvector().sub(enemy->Position(), m_object->Position());
    const float straight = way.magnitude();
    follow(*enemy, straight);
    // One who stands higher or lower is as near as the parameters have it, if only he is within its reach across.
    return std::max(m_object->drive().frame().flat(way).magnitude(),
        straight - (m_current_min_distance - get_min_distance()));
}

float CMeleeChecker::get_min_distance() const
{
    return m_kept_off ? m_current_min_distance : std::min(m_current_min_distance, m_reach);
}

float CMeleeChecker::get_max_distance() const
{
    const float authored = m_max_attack_distance - (m_min_attack_distance - m_current_min_distance);
    return m_kept_off ? authored : std::min(authored, std::max(m_touches, get_min_distance()));
}

void CMeleeChecker::on_hit_attempt(bool hit_success)
{
    // добавить новый элемент в стек
    for (u32 i = HIT_STACK_SIZE - 1; i > 0; i--)
        m_hit_stack[i] = m_hit_stack[i - 1];
    m_hit_stack[0] = hit_success;

    // проверить однородность стека
    bool stack_similar = true;
    for (u32 i = 1; i < HIT_STACK_SIZE; i++)
        if (m_hit_stack[i] != hit_success)
        {
            stack_similar = false;
            break;
        }

    if (!stack_similar)
        return;

    // обновить m_current_min_distance
    if (hit_success)
    {
        if (m_current_min_distance + m_as_step < m_min_attack_distance)
            m_current_min_distance += m_as_step;
        else
            m_current_min_distance = m_min_attack_distance;
    }
    else
    {
        if (m_current_min_distance > m_as_min_dist + m_as_step)
            m_current_min_distance -= m_as_step;
        else
            m_current_min_distance = m_as_min_dist;
    }
}

bool CMeleeChecker::can_start_melee(const CEntityAlive* enemy)
{
    if (!m_object->EnemyMan.see_enemy_now(enemy))
    {
        return false;
    }

    return distance_to_enemy(enemy) < get_min_distance();
}

bool CMeleeChecker::should_stop_melee(const CEntityAlive* enemy)
{
    return distance_to_enemy(enemy) > get_max_distance();
}

bool CMeleeChecker::is_near(const CEntityAlive* enemy) const
{
    return m_object->EnemyMan.see_enemy_now(enemy) &&
        enemy->Position().distance_to(m_object->Position()) < m_current_min_distance;
}
