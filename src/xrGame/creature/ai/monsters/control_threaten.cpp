#include "StdAfx.h"
#include "creature/ai/monsters/control_threaten.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_animation.h"
#include "creature/ai/monsters/control_direction.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\beast_blows.ltx
struct Threatening
{
    float faces_within; // degrees
    float turn_speed; // radians a second

    void Read(const Tuning::Section& in)
    {
        in(faces_within, "faces_within");
        in(turn_speed, "turn_speed");
    }
};
const Tuning::Table<Threatening> g_threatening{"engine_beast_threat"};
} // namespace

void CControlThreaten::reinit() { inherited::reinit(); }
void CControlThreaten::activate()
{
    m_man->capture_pure(this);
    m_man->subscribe(this, ControlCom::eventAnimationSignal);
    m_man->subscribe(this, ControlCom::eventAnimationEnd);

    m_man->path_stop(this);
    m_man->move_stop(this);

    //////////////////////////////////////////////////////////////////////////
    // set direction
    // data() returns null when this com lost the capture - VERIFY vanishes in release.
    SControlDirectionData* ctrl_dir = (SControlDirectionData*)m_man->data(this, ControlCom::eControlDir);
    if (!ctrl_dir)
        return;
    ctrl_dir->heading.target_speed = g_threatening->turn_speed;
    ctrl_dir->heading.target_angle = m_man->direction().angle_to_target(m_object->EnemyMan.known_position());

    //////////////////////////////////////////////////////////////////////////
    IKinematicsAnimated* skel = smart_cast<IKinematicsAnimated*>(m_object->Visual());

    SControlAnimationData* ctrl_anim = (SControlAnimationData*)m_man->data(this, ControlCom::eControlAnimation);
    if (!ctrl_anim)
        return;
    ctrl_anim->global.set_motion(skel->ID_Cycle_Safe(m_data.animation.c_str()));
    ctrl_anim->global.actual = false;

    m_man->animation().add_anim_event(
        skel->LL_MotionID(m_data.animation.c_str()), m_data.time, CControlAnimation::eAnimationCustom);
}

void CControlThreaten::update_schedule()
{
    // update direction (face to enemy here)
    if (m_object->EnemyMan.get_enemy())
    {
        SControlDirectionData* ctrl_dir = (SControlDirectionData*)m_man->data(this, ControlCom::eControlDir);
        if (!ctrl_dir)
            return;
        ctrl_dir->heading.target_angle = m_man->direction().angle_to_target(m_object->EnemyMan.known_position());
    }
}

void CControlThreaten::on_release()
{
    m_man->release_pure(this);
    m_man->unsubscribe(this, ControlCom::eventAnimationEnd);
    m_man->unsubscribe(this, ControlCom::eventAnimationSignal);
}

bool CControlThreaten::check_start_conditions()
{
    if (is_active())
        return false;
    if (m_man->is_captured_pure())
        return false;

    const CEntityAlive* enemy = m_object->EnemyMan.get_enemy();
    if (!enemy)
        return false;
    // check if faced enemy
    if (!m_man->direction().is_face_target(m_object->EnemyMan.known_position(), deg2rad(g_threatening->faces_within)))
        return false;

    return true;
}

void CControlThreaten::on_event(ControlCom::EEventType type, ControlCom::IEventData* dat)
{
    switch (type)
    {
    case ControlCom::eventAnimationEnd:
    {
        m_man->notify(ControlCom::eventThreatenEnd, nullptr);
        break;
    }
    case ControlCom::eventAnimationSignal:
    {
        SAnimationSignalEventData* event_data = (SAnimationSignalEventData*)dat;
        if (event_data->event_id == CControlAnimation::eAnimationCustom)
            m_object->on_threaten_execute();
        break;
    }
    default: break;
    }
}
