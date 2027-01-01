#include "StdAfx.h"
#include "creature/ai/monsters/burer/burer_state_attack_gravi.h"
#include "creature/ai/monsters/parts/gravi_wave.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/control_direction.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/state.h"
#include "object/GameObject.h"
#include "object/script_entity.h"
#include "xrCore/Tuning.h"

namespace
{
struct BurerGravi
{
    float faces_within;
    void Read(const Tuning::Section& in)
    {
        in(faces_within, "faces_within");
    }
};
const Tuning::Table<BurerGravi> g_burer_gravi{"engine_burer_gravi"};
} // namespace

CStateBurerAttackGravi::CStateBurerAttackGravi(CBaseMonster* monster)
    : inherited(monster), m_wave(monster->part<GraviWave>())
{
}

void CStateBurerAttackGravi::initialize()
{
    inherited::initialize();
    m_action = ACTION_GRAVI_STARTED;
    m_time_gravi_started = 0;
    m_anim_end_tick = 0;
    m_next_gravi_allowed_tick = xr_current_time() + m_wave->numbers().rest;
    m_wave->order(false);
    object->set_script_capture(false);
}

void CStateBurerAttackGravi::execute()
{
    face_enemy();

    const bool triple = m_wave->in_three();

    switch (m_action)
    {
    case ACTION_GRAVI_STARTED:
    {
        object->anim().set_override_animation(eAnimGraviFire, 0);

        if (!m_time_gravi_started)
        {
            float const time = object->anim().get_animation_length(eAnimGraviFire, 0);
            m_anim_end_tick = xr_current_time() + TTime(time * 1000);
            m_time_gravi_started = Device.dwTimeGlobal;
            m_wave->prepare();
        }
        if (triple && xr_current_time() <= m_anim_end_tick)
            break;

        m_action = ACTION_GRAVI_CONTINUE;
        break;
    }
    case ACTION_GRAVI_CONTINUE:
    {
        const u32 anim_idx = triple ? 1 : 0;
        object->anim().set_override_animation(eAnimGraviFire, anim_idx);

        const float dist = object->Position().distance_to(object->EnemyMan.known_position());

        const GraviWave::Numbers& numbers = m_wave->numbers();
        float time_to_hold = (abs(dist - numbers.nearest) / numbers.nearest);
        clamp(time_to_hold, 0.f, 1.f);
        time_to_hold *= float(numbers.hold);

        if (m_time_gravi_started + u32(time_to_hold) >= Device.dwTimeGlobal)
            break;

        m_action = ACTION_GRAVI_FIRE;

        if (triple)
        {
            object->anim().clear_override_animation();
            object->anim().set_override_animation(eAnimGraviFire, 2);
            float const time = object->anim().get_animation_length(eAnimGraviFire, 2);
            m_anim_end_tick = xr_current_time() + TTime(time * 1000);
        }
        break;
    }
    case ACTION_GRAVI_FIRE:
    {
        const u32 anim_idx = triple ? 2 : 0;
        object->anim().set_override_animation(eAnimGraviFire, anim_idx);

        m_wave->send();

        m_action = ACTION_WAIT_ANIM_END;
        break;
    }
    case ACTION_WAIT_ANIM_END:
    {
        if (xr_current_time() > m_anim_end_tick)
        {
            m_action = ACTION_COMPLETED;
        }
    }
    case ACTION_COMPLETED:
        break;
    } // switch (m_action)
}

void CStateBurerAttackGravi::finalize()
{
    inherited::finalize();
    object->set_script_capture(true);
}

void CStateBurerAttackGravi::critical_finalize()
{
    inherited::critical_finalize();

    m_wave->stop_preparing();
    object->set_script_capture(false);
}

bool CStateBurerAttackGravi::check_start_conditions()
{
    if (!m_wave)
        return false;
    if (m_wave->ordered())
        return true;
    float dist = object->Position().distance_to(object->EnemyMan.known_position());
    if (xr_current_time() < m_next_gravi_allowed_tick)
        return false;
    if (dist < m_wave->numbers().nearest)
        return false;
    if (dist > m_wave->numbers().farthest)
        return false;
    if (!object->EnemyMan.see_enemy_now())
        return false;
    if (!object->control().direction().is_face_target(
            object->EnemyMan.known_position(), deg(g_burer_gravi->faces_within)))
        return false;

    return true;
}

bool CStateBurerAttackGravi::check_completion()
{
    return m_action == ACTION_COMPLETED;
}
