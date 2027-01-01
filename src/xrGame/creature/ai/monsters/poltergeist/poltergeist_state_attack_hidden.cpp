#include "StdAfx.h"
#include "creature/ai/monsters/poltergeist/poltergeist_state_attack_hidden.h"
#include "creature/ai/monsters/states/monster_state_home_point_attack.h"
#include "creature/sound_player.h"
#include "xrCore/_vector3d_ext.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/ai_monster_shared_data.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/control_path_builder_base.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "creature/ai/monsters/state_defs.h"
#include "creature/ai/monsters/state_tree.h"
#include "base/ai_space.h"
#include "creature/CustomMonster.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "xrCore/Tuning.h"

namespace
{
struct HiddenPoltergeist
{
    float ring, one_way_for;
    u32 directions;
    float ring_step, ring_least, way_end;
    u32 rebuild;
    void Read(const Tuning::Section& in)
    {
        in(ring, "detection_fly_around_distance");
        in(one_way_for, "detection_fly_around_change_direction_time");
        in(directions, "directions", 1, 360);
        in(ring_step, "ring_step");
        in(ring_least, "ring_least");
        in(way_end, "way_end");
        in(rebuild, "rebuild");
    }
};
const Tuning::Table<HiddenPoltergeist> g_hidden_poltergeist{"engine_poltergeist_hidden"};
} // namespace

std::span<const StateNode> CStatePoltergeistAttackHidden::tree()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateMonsterAttackMoveToHomePoint>(eStateAttack_MoveToHomePoint),
    };
    return nodes;
}

CStatePoltergeistAttackHidden::CStatePoltergeistAttackHidden(CBaseMonster* monster)
    : inherited(monster)
{
    const HiddenPoltergeist& rules = *g_hidden_poltergeist;
    const pcstr section = monster->cNameSect().c_str();
    m_fly_radius = pSettings->read_if_exists<float>(section, "detection_fly_around_distance", rules.ring);
    m_fly_side_time =
        pSettings->read_if_exists<float>(section, "detection_fly_around_change_direction_time", rules.one_way_for);
}

void CStatePoltergeistAttackHidden::initialize()
{
    inherited::initialize();
    object->path().prepare_builder();
    m_fly_side_select_tick = 0;
    m_fly_radius_factor = 1.f;
}

void CStatePoltergeistAttackHidden::select_target_for_move()
{
    CEntityAlive const* const enemy = object->EnemyMan.get_enemy();
    Fvector const enemy_pos = object->EnemyMan.known_position();
    Fvector const self_pos = object->Position();

    Fvector const self2enemy = enemy_pos - self_pos;

    float const fly_radius = m_fly_radius * m_fly_radius_factor;

    Fvector const enemy_dir = normalize(enemy->Direction());
    Fvector const front_point = enemy_pos + (enemy_dir * fly_radius);

    if (xr_current_time() > m_fly_side_select_tick)
    {
        Fvector const self2front = front_point - self_pos;
        bool left_side = self2enemy.x * self2front.z - self2enemy.z * self2front.x > 0.f;
        if (Random.randI(2))
        {
            left_side ^= true;
        }

        m_fly_left = left_side;
        m_fly_side_select_tick = xr_current_time() + u32(1000 * m_fly_side_time);
    }

    Fvector const enemy2self = -fly_radius * normalize(self2enemy);

    const HiddenPoltergeist& rules = *g_hidden_poltergeist;
    float const move_scan_angle = deg2rad(360.f) / float(rules.directions);

    for (u32 index = 0; index < rules.directions; ++index)
    {
        float const angle = move_scan_angle * (index + 1) * (m_fly_left ? -1.f : +1.f);

        Fvector const scan_point = enemy_pos + rotate_point(enemy2self, angle);

        if (ai().level_graph().valid_vertex_position(scan_point))
        {
            m_target = scan_point;
            m_target_vertex = ai().level_graph().vertex_id(m_target);

            m_fly_radius_factor += rules.ring_step;
            if (m_fly_radius_factor > 1.f)
            {
                m_fly_radius_factor = 1.f;
            }

            return;
        }
    }

    m_fly_radius_factor -= rules.ring_step;
    if (m_fly_radius_factor < rules.ring_least)
    {
        m_fly_radius_factor = rules.ring_least;
    }

    m_target = self_pos;
    m_target_vertex = object->ai_location().level_vertex_id();
}

bool CStatePoltergeistAttackHidden::check_home_point()
{
    if (prev_substate != eStateAttack_MoveToHomePoint)
    {
        if (get_state(eStateAttack_MoveToHomePoint)->check_start_conditions())
            return true;
    }
    else
    {
        if (!get_state(eStateAttack_MoveToHomePoint)->check_completion())
            return true;
    }

    return false;
}

void CStatePoltergeistAttackHidden::execute()
{
    if (check_home_point())
    {
        select_state(eStateAttack_MoveToHomePoint);
        get_state_current()->execute();
        prev_substate = current_substate;
        return;
    }
    else
    {
        current_substate = (u32)eStateUnknown;
        prev_substate = current_substate;
    }

    select_target_for_move();

    object->path().set_target_point(m_target, m_target_vertex);
    object->path().set_rebuild_time(g_hidden_poltergeist->rebuild);
    object->path().set_distance_to_end(g_hidden_poltergeist->way_end);
    object->path().set_use_covers(false);

    object->anim().m_tAction = ACT_RUN;
    object->anim().accel_activate(eAT_Aggressive);
    object->anim().accel_set_braking(false);
    object->sound().play(MonsterSound::eMonsterSoundAggressive, 0, 0, object->db().m_dwAttackSndDelay);
}
