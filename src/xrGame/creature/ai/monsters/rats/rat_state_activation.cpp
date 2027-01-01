#include "pch_script.h"
#include "creature/ai/monsters/rats/ai_rat.h"
#include "xrAICore/Navigation/game_level_cross_table.h"
#include "xrAICore/Navigation/game_graph.h"
#include "base/ai/monsters/rats/ai_rat_space.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "creature/memory_manager.h"
#include "creature/enemy_manager.h"
#include "item/item_manager.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "creature/movement_manager.h"
#include "creature/sound_player.h"
#include "base/ai_monster_space.h"
#include "creature/CustomMonster.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "base/object_manager.h"
#include "xrEngine/ObjectRef.h"

#include "creature/ai/monsters/rats/ai_rat_impl.h"
#include "creature/ai/monsters/rats/rat_rules.h"

using namespace RatSpace;

void CAI_Rat::activate_state_free_active()
{
    m_tSpawnPosition.set(m_home_position);
    m_fGoalChangeDelta = m_fSafeGoalChangeDelta;
    m_tVarGoal.set(m_tGoalVariation);
    m_fASpeed = m_fAngleSpeed;

    if (bfCheckIfGoalChanged())
    {
        if ((Position().distance_to(m_tSpawnPosition) > m_fStableDistance) ||
            (::Random.randF(0, 1) > m_fChangeActiveStateProbability))
            if (Position().distance_to(m_home_position) > m_fMaxHomeRadius)
                m_fSpeed = m_fSafeSpeed = m_fMaxSpeed;
            else
                vfChooseNewSpeed();
        else
        {
            if (can_stand_here())
                vfRemoveActiveMember();
        }
    }

    if ((fis_zero(m_fSpeed) &&
            (angle_difference(movement().m_body.target.yaw, movement().m_body.current.yaw) <
                deg2rad(g_rat->faces_within))))
        vfChooseNewSpeed();

    vfUpdateTime(m_fTimeUpdateDelta);

    set_movement_type(false);

    sound().play(eRatSoundVoice, g_rat->voice_every.y, g_rat->voice_every.x);
}

void CAI_Rat::activate_state_free_passive()
{
    if (memory().enemy().selected())
    {
        m_fGoalChangeTime = 0;
        add_active_member(true);
        return;
    }

    if (m_fMorale < m_fMoraleNormalValue)
    {
        add_active_member(true);
        return;
    }

    if ((m_tLastSound.dwTime >= m_dwLastUpdateTime) &&
        ((!m_tLastSound.tpEntity) || (m_tLastSound.tpEntity->g_Team() != g_Team())))
    {
        add_active_member(true);
        return;
    }

    m_fSpeed = 0.f;

    vfAddStandingMember();
    add_active_member();

    sound().play(eRatSoundVoice, g_rat->voice_every.y, g_rat->voice_every.x);
}

void CAI_Rat::activate_turn()
{
    float m_heading, m_pitch;
    Fvector m_dest_direction;
    Fvector m_enemy_position = get_enemy()->Position();
    Fvector m_temp = Position();
    // One square root for the three components, not one each.
    const float m_dist = m_temp.distance_to(m_enemy_position);
    m_dest_direction.x = (m_enemy_position.x - m_temp.x) / m_dist;
    m_dest_direction.y = (m_enemy_position.y - m_temp.y) / m_dist;
    m_dest_direction.z = (m_enemy_position.z - m_temp.z) / m_dist;
    m_dest_direction.getHP(m_heading, m_pitch);
    set_pitch(m_pitch, m_heading);
    m_tGoalDir = m_enemy_position;
}

void CAI_Rat::activate_state_move()
{
    vfUpdateTime(m_fTimeUpdateDelta);

    m_fSpeed = m_fAttackSpeed;

    set_movement_type(true, true);
}

void CAI_Rat::activate_move()
{
    vfUpdateTime(m_fTimeUpdateDelta);
    m_fSpeed = m_fSafeSpeed = m_fMaxSpeed;
    set_movement_type(m_bWayCanAdjustSpeed, m_bWayStraightForward);
}

void CAI_Rat::activate_state_attack_range()
{
    if (!m_attack_rebuild)
    {
        time_attack_rebuild = Device.dwTimeGlobal;
        m_attack_rebuild = true;
    }

    if (m_attack_rebuild && Device.dwTimeGlobal - time_attack_rebuild > g_rat->attacks_on_for)
    {
        m_attack_rebuild = false;
    }

    m_fSpeed = 0.f;

    fire(true);

    set_movement_type(false);
}

void CAI_Rat::activate_state_free_recoil()
{
    m_fSpeed = m_fSafeSpeed = m_fMaxSpeed;

    set_movement_type(true, true);

    sound().play(eRatSoundVoice, g_rat->voice_every.y, g_rat->voice_every.x);
}
void CAI_Rat::activate_state_home()
{
    m_tSpawnPosition.set(m_home_position);
    m_fGoalChangeDelta = m_fSafeGoalChangeDelta;
    m_tVarGoal.set(m_tGoalVariation);
    m_fASpeed = m_fAngleSpeed;
    m_fSpeed = m_fSafeSpeed = m_fAttackSpeed;
    vfUpdateTime(m_fTimeUpdateDelta);

    m_fSpeed = m_fAttackSpeed;

    set_movement_type();
}

void CAI_Rat::activate_state_eat()
{
    Fvector temp_position;
    memory().item().selected()->Center(temp_position);

    if ((Device.dwTimeGlobal - m_previous_query_time > g_rat->goes_on_for) || !m_previous_query_time)
        m_tGoalDir.set(temp_position);

    vfUpdateTime(m_fTimeUpdateDelta);

    bool a = temp_position.distance_to(Position()) <= m_fAttackDistance;
    Fvector direction;
    direction.sub(temp_position, Position());
    float y, p;
    direction.getHP(y, p);
    if (a && angle_difference(y, -movement().m_body.current.yaw) < deg2rad(g_rat->faces_within))
    {
        m_fSpeed = 0;
        if (Device.dwTimeGlobal - m_previous_query_time > m_dwHitInterval)
        {
            m_previous_query_time = Device.dwTimeGlobal;
            const CEntityAlive* const_corpse = smart_cast<const CEntityAlive*>(memory().item().selected());
            VERIFY(const_corpse);
            CEntityAlive* corpse = const_cast<CEntityAlive*>(const_corpse);
            VERIFY(corpse);
            corpse->m_fFood -= m_fHitPower / g_rat->food_bitten;
        }
        m_bFiring = true;
        set_movement_type(false);
        sound().play(eRatSoundEat);
    }
    else
    {
        sound().remove_active_sounds(u32(-1));
        if (!a)
            m_fSpeed = m_fMaxSpeed;
        else
            m_fSpeed = 0.f;
        set_movement_type(true, true);
    }
}
