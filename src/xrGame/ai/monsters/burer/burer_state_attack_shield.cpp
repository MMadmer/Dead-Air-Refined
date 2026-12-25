#include "StdAfx.h"
#include "ai/monsters/burer/burer_state_attack_shield.h"
#include "ai/monsters/parts/shield.h"
#include "ai/monsters/basemonster/base_monster.h"
#include "ai/monsters/control_animation_base.h"
#include "ai/monsters/monster_enemy_manager.h"
#include "ai/monsters/state.h"
#include "GameObject.h"
#include "ParticlesPlayer.h"
#include "script_entity.h"
#include "xrEngine/Feel_Touch.h"

CStateBurerShield::CStateBurerShield(CBaseMonster* monster) : inherited(monster), m_shield(monster->part<Shield>()) {}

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
        m_shield->set(true);
    }

    if (m_started && m_shield->numbers().glow && xr_current_time() > m_next_particle_allowed)
    {
        object->CParticlesPlayer::StartParticles(
            m_shield->numbers().glow, Fvector().set(0, 1, 0), object->ID(), -1, true);

        m_next_particle_allowed = xr_current_time() + m_shield->numbers().glow_period;
    }

    face_enemy();
    object->set_action(ACT_STAND_IDLE);

    object->anim().set_override_animation(m_started ? eAnimShieldContinue : eAnimShieldStart);
}

void CStateBurerShield::finalize()
{
    inherited::finalize();
    m_shield->set(false);
    object->set_script_capture(true);
}

void CStateBurerShield::critical_finalize()
{
    inherited::critical_finalize();
    m_shield->set(false);
    object->set_script_capture(false);
}

bool CStateBurerShield::check_start_conditions()
{
    if (!m_shield)
        return false;
    if (xr_current_time() < m_last_shield_started + m_shield->numbers().lasts + m_shield->numbers().rest)
        return false;

    if (!object->EnemyMan.enemy_see_me_now())
        return false;

    return true;
}

bool CStateBurerShield::check_completion()
{
    if (xr_current_time() > m_last_shield_started + m_shield->numbers().lasts)
        return true;

    return m_shield->is_needless();
}
