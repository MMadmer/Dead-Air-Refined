#include "StdAfx.h"
#include "ai/monsters/burer/burer_state_attack_shield.h"
#include "ai/monsters/state_monster.h"
#include "ai/monsters/burer/burer.h"

void CStateBurerShield::initialize()
{
    inherited::initialize();
    object->set_script_capture(false);
    m_last_shield_started = xr_current_time();
    m_next_particle_allowed = 0;
    m_started = false;

    MotionID motion;
    object->anim().get_animation_info(eAnimShieldStart, 0, motion, m_shield_start_anim_length_sec);
}

void CStateBurerShield::execute()
{
    if (!m_started) // && xr_current_time() > m_last_shield_started + TTime(m_shield_start_anim_length_sec*1000) )
    {
        m_started = true;
        object->ActivateShield();
    }

    if (m_started && object->m_shield_keep_particle && xr_current_time() > m_next_particle_allowed)
    {
        object->CParticlesPlayer::StartParticles(
            object->m_shield_keep_particle, Fvector().set(0, 1, 0), object->ID(), -1, true);

        m_next_particle_allowed = xr_current_time() + object->m_shield_keep_particle_period;
    }

    object->face_enemy();
    object->set_action(ACT_STAND_IDLE);

    object->anim().set_override_animation(m_started ? eAnimShieldContinue : eAnimShieldStart);
}

void CStateBurerShield::finalize()
{
    inherited::finalize();
    object->DeactivateShield();
    object->set_script_capture(true);
}

void CStateBurerShield::critical_finalize()
{
    inherited::critical_finalize();
    object->DeactivateShield();
    object->set_script_capture(false);
}

bool CStateBurerShield::check_start_conditions()
{
    if (xr_current_time() < m_last_shield_started + object->m_shield_time + object->m_shield_cooldown)
        return false;

    if (!object->EnemyMan.enemy_see_me_now())
        return false;

    return true;
}

bool CStateBurerShield::check_completion()
{
    if (xr_current_time() > m_last_shield_started + object->m_shield_time)
        return true;

    return object->CanDeactivateShieldEarly();
}
