#include "StdAfx.h"
#include "creature/ai/monsters/control_run_attack.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "base/ai/monsters/monster_velocity_space.h"
#include "creature/ai/monsters/control_movement_base.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/ai_monster_utils.h"
#include "creature/ai/monsters/control_animation.h"
#include "creature/ai/monsters/control_direction.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/control_movement.h"
#include "creature/ai/monsters/control_path_builder.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\beast_blows.ltx
struct RunBlow
{
    float faces_within; // degrees
    float speed_within;
    float turn_speed; // radians a second

    void Read(const Tuning::Section& in)
    {
        in(faces_within, "faces_within");
        in(speed_within, "speed_within");
        in(turn_speed, "turn_speed");
    }
};
const Tuning::Table<RunBlow> g_run_blow{"engine_beast_run_blow"};
} // namespace

void CControlRunAttack::load(LPCSTR section)
{
    read_distance(section, "Run_Attack_Dist", m_min_dist, m_max_dist);
    read_delay(section, "Run_Attack_Delay", m_min_delay, m_max_delay);
}

void CControlRunAttack::reinit()
{
    CControl_ComCustom<>::reinit();

    m_time_next_attack = 0;
}

void CControlRunAttack::activate()
{
    m_man->capture_pure(this);
    m_man->subscribe(this, ControlCom::eventAnimationEnd);
    m_man->subscribe(this, ControlCom::eventAnimationStart);

    m_man->path_stop(this);
    m_man->move_stop(this);

    //////////////////////////////////////////////////////////////////////////

    // data() genuinely returns null when this com is not the current capturer, and VERIFY is a
    // release no-op - the combat crash class this whole family fixes.
    SControlDirectionData* ctrl_dir = (SControlDirectionData*)m_man->data(this, ControlCom::eControlDir);
    if (!ctrl_dir)
        return;
    ctrl_dir->heading.target_speed = g_run_blow->turn_speed;
    ctrl_dir->heading.target_angle = m_man->direction().angle_to_target(m_object->EnemyMan.known_position());

    //////////////////////////////////////////////////////////////////////////

    SControlAnimationData* ctrl_anim = (SControlAnimationData*)m_man->data(this, ControlCom::eControlAnimation);
    if (!ctrl_anim)
        return;

    ctrl_anim->global.set_motion(Random.pick(m_motions));
    ctrl_anim->global.actual = false;
}

void CControlRunAttack::on_release()
{
    m_man->unlock(this, ControlCom::eControlPath);
    m_man->release_pure(this);
    m_man->unsubscribe(this, ControlCom::eventAnimationEnd);
    m_man->unsubscribe(this, ControlCom::eventAnimationStart);
}

bool CControlRunAttack::check_start_conditions()
{
    if (m_motions.empty() || is_active())
        return false;
    if (m_man->is_captured_pure())
        return false;

    const CEntityAlive* enemy = m_object->EnemyMan.get_enemy();
    if (!enemy)
        return false;
    // check if faced enemy
    if (!m_man->direction().is_face_target(m_object->EnemyMan.known_position(), deg2rad(g_run_blow->faces_within)))
        return false;

    float dist = m_object->EnemyMan.known_position().distance_to(m_object->Position());
    // check distance to enemy
    if ((dist > m_max_dist) || (dist < m_min_dist))
        return false;

    // check if run state, speed
    SVelocityParam& velocity_run = m_object->move().get_velocity(MonsterMovement::eVelocityParameterRunNormal);
    if (!fsimilar(m_man->movement().velocity_current(), velocity_run.velocity.linear, g_run_blow->speed_within))
        return false;

    if (m_time_next_attack > time())
        return false;

    return true;
}

void CControlRunAttack::on_event(ControlCom::EEventType type, ControlCom::IEventData* dat)
{
    switch (type)
    {
    case ControlCom::eventAnimationEnd:
    {
        m_time_next_attack = time() + Random.randI(m_min_delay, m_max_delay);
        m_man->notify(ControlCom::eventRunAttackEnd, nullptr);
        break;
    }
    case ControlCom::eventAnimationStart: // handle blend params
    {
        // set animation speed
        [[maybe_unused]] const auto ctrl_data_anim = static_cast<SControlAnimationData*>(m_man->data(this, ControlCom::eControlAnimation));

        const auto blend = m_man->animation().current_blend();
        if (!ctrl_data_anim || !blend)
            break;

        // animation time
        float anim_time = blend->timeTotal / blend->speed;

        // run velocity
        u32 velocity_mask = MonsterMovement::eVelocityParameterRunNormal;
        SVelocityParam& velocity = m_object->move().get_velocity(velocity_mask);

        // distance
        float path_dist = anim_time * velocity.velocity.linear;

        Fvector dir;
        dir.sub(m_object->EnemyMan.known_position(), m_object->Position());
        dir.normalize_safe();

        Fvector target_position;
        target_position.mad(m_object->Position(), dir, path_dist);

        if (!m_man->build_path_line(
                this, target_position, u32(-1), velocity_mask | MonsterMovement::eVelocityParameterStand))
        {
            m_man->notify(ControlCom::eventRunAttackEnd, nullptr);
        }
        else
        {
            // enable path
            SControlPathBuilderData* ctrl_path = (SControlPathBuilderData*)m_man->data(this, ControlCom::eControlPath);
            VERIFY(ctrl_path);
            ctrl_path->enable = true;

            m_man->lock(this, ControlCom::eControlPath);

            SControlMovementData* ctrl_move = (SControlMovementData*)m_man->data(this, ControlCom::eControlMovement);
            VERIFY(ctrl_move);
            ctrl_move->velocity_target = velocity.velocity.linear;
            ctrl_move->acc = flt_max;
        }
        break;
    }
    default: break;
    }
}
