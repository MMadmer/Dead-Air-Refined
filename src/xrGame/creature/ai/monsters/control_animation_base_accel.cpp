#include "StdAfx.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/detail_path_manager.h"
#include "base/ai/monsters/monster_velocity_space.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/control_combase.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/control_movement.h"
#include "creature/ai/monsters/control_path_builder.h"
#include "creature/ai/monsters/motion_set.h"
#include "creature/movement_manager.h"
#include "xrNav/Path.h"

#ifdef DEBUG
#include "creature/ai/monsters/basemonster/base_monster.h"
#endif

void CControlAnimationBase::accel_init() { m_accel.active = false; }
void CControlAnimationBase::accel_load(pcstr section)
{
    m_accel.calm = pSettings->r_float(section, "Accel_Calm");
    m_accel.aggressive = pSettings->r_float(section, "Accel_Aggressive");
}

void CControlAnimationBase::accel_activate(EAccelType type)
{
    m_accel.active = true;
    m_accel.type = type;

    m_accel.enable_braking = true;
}

float CControlAnimationBase::accel_get(EAccelValue val) const
{
    if (!accel_active(val))
        return flt_max;

    switch (m_accel.type)
    {
    default:
    case eAT_Calm: return m_accel.calm;
    case eAT_Aggressive: return m_accel.aggressive;
    }
}

// -----------------------------------------------------------------------------------------

// The motion of the pair that fits the speed, and how fast it plays at it.
bool CControlAnimationBase::accel_chain_get(
    float cur_speed, EMotionAnim target_anim, EMotionAnim& new_anim, float& a_speed)
{
    VERIFY2(_abs(cur_speed) < 1000, "CControlAnimationBase cur_speed too big");

    for (const MotionSet::SpeedUp& pair : m_set->speed_ups())
    {
        if ((target_anim != pair.from && target_anim != pair.to) || !has(pair.from) || !has(pair.to))
            continue;

        const auto range = [this](EMotionAnim motion) {
            const SVelocityParam& gait = m_anim_storage[motion]->velocity;
            return std::pair{gait.velocity.linear * gait.min_factor, gait.velocity.linear * gait.max_factor};
        };
        const auto within = [cur_speed](const std::pair<float, float>& speeds) {
            return speeds.first <= cur_speed + EPS_L && cur_speed <= speeds.second + EPS_L;
        };

        const auto slow = range(pair.from);
        const auto fast = range(pair.to);
        const bool goes_slow = within(slow) || cur_speed < slow.first;
        const bool goes_fast = within(fast) || cur_speed + EPS_L >= fast.second;
        R_ASSERT2(goes_slow || goes_fast, "probably incompatible speed ranges");

        // Of two motions that both fit, the one asked for is played.
        new_anim = goes_fast && (!goes_slow || target_anim == pair.to) ? pair.to : pair.from;
        const float anim_speed = GetAnimSpeed(new_anim);
        VERIFY2(_abs(anim_speed) < 1000, "CControlAnimationBase GetAnimSpeed returns too big speed");
        a_speed = anim_speed * cur_speed / m_anim_storage[new_anim]->velocity.velocity.linear;
        VERIFY2(_abs(a_speed) < 1000, "CControlAnimationBase a_speed too big");
        return true;
    }
    return false;
}

#ifdef DEBUG
void CControlAnimationBase::accel_chain_test() const
{
    for (const MotionSet::SpeedUp& pair : m_set->speed_ups())
    {
        if (!has(pair.from) || !has(pair.to))
            continue;

        const SAnimItem& slow = *m_anim_storage[pair.from];
        const SAnimItem& fast = *m_anim_storage[pair.to];
        VERIFY2(fast.velocity.velocity.linear * fast.velocity.min_factor <
                slow.velocity.velocity.linear * slow.velocity.max_factor,
            make_string("Incompatible speed ranges. Monster[%s] From animation [%s] To animation [%s]",
                m_object->cName().c_str(), slow.target_name.c_str(), fast.target_name.c_str()));
    }
}
#endif

bool CControlAnimationBase::accel_check_braking(float before_interval, float nominal_speed)
{
    if (!m_man->path_builder().is_moving_on_path())
        return (braking_mode = false);
    if (!accel_active(eAV_Braking))
        return (braking_mode = false);

    const auto& detail = m_man->path_builder().detail();
    const auto& path = detail.path();
    const u32 current_index = detail.curr_travel_point_index();
    if (current_index >= path.size() || path[current_index].velocity == MonsterMovement::eVelocityParameterStand)
        return (braking_mode = false);

    const float acceleration = accel_get(eAV_Braking);
    float braking_dist =
        (nominal_speed * ((braking_mode) ? nominal_speed : m_man->movement().velocity_current())) / (2 * acceleration);

    braking_dist += before_interval;
    if (m_man->path_builder().is_path_end(braking_dist))
        return (braking_mode = true);

    // проверить точки пути, где необходимо остановиться
    float dist = 0.f; // дистанция до найденной точки
    for (u32 i = current_index + 1; i < path.size(); ++i)
    {
        dist += path[i].position.distance_to(path[i - 1].position);

        if (path[i].velocity == MonsterMovement::eVelocityParameterStand)
        {
            if (dist < braking_dist)
                return (braking_mode = true);
            else
                break;
        }
    }

    return (braking_mode = false);
}
