#include "StdAfx.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/control_movement_base.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "base/ai/monsters/monster_velocity_space.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/control_combase.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/control_movement.h"
#include "creature/ai/monsters/control_path_builder.h"
#include "creature/ai/monsters/motion_set.h"
#include "creature/movement_manager.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\beast_gait.ltx
struct Hurry
{
    float hurries;
    void Read(const Tuning::Section& in) { in(hurries, "hurries"); }
};
const Tuning::Table<Hurry> g_hurry{"engine_beast_held"};

struct Rate
{
    float plays_at_least;
    void Read(const Tuning::Section& in) { in(plays_at_least, "plays_at_least", 0.f); }
};
const Tuning::Table<Rate> g_rate{"engine_beast_motion"};
} // namespace

void CControlAnimationBase::accel_init()
{
    accel_deactivate();
    m_accel.type = eAT_Calm;
}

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
    // A script has the speeds it asks for at once.
    if (!accel_active(val) && m_object->GetScriptControl())
        return flt_max;

    // Whose state does not plan his stops slows down as hard as he can.
    if (val == eAV_Braking && !accel_active(val))
        return _max(m_accel.aggressive, beast::going->hard_braking);

    // Who is told nothing of it walks off calmly and runs off with all he has.
    EAccelType type = m_accel.type;
    if (!accel_active(val))
    {
        const float walk =
            _abs(m_object->move().get_velocity(MonsterMovement::eVelocityParameterWalkNormal).velocity.linear);
        const float goes = has(m_asked) ? _abs(m_anim_storage[m_asked]->velocity.velocity.linear) : 0.f;
        type = goes > g_hurry->hurries * walk ? eAT_Aggressive : eAT_Calm;
    }
    const float accel = type == eAT_Aggressive ? m_accel.aggressive : m_accel.calm;
    return accel > 0.f ? accel : flt_max;
}

// -----------------------------------------------------------------------------------------

// Which gait of a pair goes at a speed: by what it will be when the motion has come in. The motion of a gait nobody has
// measured is played as fast as the body goes.
bool CControlAnimationBase::gait_of_pair(
    const float speed, const float soon, const EMotionAnim asked, EMotionAnim& fit, float& rate)
{
    for (const MotionSet::SpeedUp& pair : m_set->speed_ups())
    {
        if ((asked != pair.from && asked != pair.to) || !has(pair.from) || !has(pair.to))
            continue;

        std::optional<bool> shows_fast;
        if (prev_motion == pair.from)
            shows_fast = false;
        else if (prev_motion == pair.to || (prev_motion == eAnimRun && m_turns_running))
            shows_fast = true;
        const bool fast = beast::goes_fast(speeds_of(pair.from), speeds_of(pair.to), soon, asked == pair.to, shows_fast);
        fit = fast ? pair.to : pair.from;

        const float full = _abs(m_anim_storage[fit]->velocity.velocity.linear);
        rate = full > EPS_L ? _max(GetAnimSpeed(fit) * speed / full, g_rate->plays_at_least) : -1.f;
        return true;
    }
    return false;
}

bool CControlAnimationBase::accel_check_braking(float before_interval, float nominal_speed)
{
    if (!m_man->path_builder().is_moving_on_path())
        return (braking_mode = false);
    if (!accel_active(eAV_Braking))
        return (braking_mode = false);

    const float acceleration = accel_get(eAV_Braking);
    float braking_dist =
        (nominal_speed * ((braking_mode) ? nominal_speed : m_man->movement().velocity_current())) / (2 * acceleration);

    braking_dist += before_interval;
    // It stops at the end alone: where its way turns it turns as it goes.
    return (braking_mode = m_man->path_builder().is_path_end(braking_dist));
}
