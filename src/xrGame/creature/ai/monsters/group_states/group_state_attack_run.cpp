#include "StdAfx.h"
#include "creature/ai/monsters/group_states/group_state_attack_run.h"
#include "base/ai/monsters/monster_velocity_space.h"
#include "creature/ai/monsters/ai_monster_squad.h"
#include "creature/ai/monsters/ai_monster_squad_manager.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/control_movement_base.h"
#include "creature/ai/monsters/control_path_builder_base.h"
#include "creature/ai/monsters/melee_checker.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/monster_home.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "creature/ai/monsters/state.h"
#include "base/ai_space.h"
#include "object/GameObject.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "xrCore/Tuning.h"

namespace
{
struct PackAttackRun
{
    Ivector2 first_aside, aside;
    float aside_share;
    Ivector2 encircles, encircles_again;
    u32 measured_every;
    float fastest, farthest_ahead, ahead_share, fastest_way_from;
    void Read(const Tuning::Section& in)
    {
        in(first_aside, "first_aside", 0, 10000000);
        in(aside, "aside", 0, 10000000);
        in(aside_share, "aside_share");
        in(encircles, "encircles", 0, 10000000);
        in(encircles_again, "encircles_again", 0, 10000000);
        in(measured_every, "measured_every");
        in(fastest, "fastest");
        in(farthest_ahead, "farthest_ahead");
        in(ahead_share, "ahead_share");
        in(fastest_way_from, "fastest_way_from");
    }
};
const Tuning::Table<PackAttackRun> g_pack_attack_run{"engine_pack_attack_run"};
} // namespace

void CStateGroupAttackRun::initialize()
{
    inherited::initialize();
    object->path().prepare_builder();

    // interception
    m_intercept_tick = Device.dwTimeGlobal;
    m_intercept.setHP(::Random.randF(M_PI * 2.f), 0);
    m_intercept.normalize_safe();
    if (!m_intercept.magnitude())
    {
        m_intercept.set(0.f, 0.f, 1.f);
    }

    m_intercept_length = Random.randI(g_pack_attack_run->first_aside.x, g_pack_attack_run->first_aside.y);

    // prediction
    m_memorized_tick = Device.dwTimeGlobal;
    m_memorized_pos = object->EnemyMan.known_position();
    m_predicted_vel = cr_fvector3(0.f);

    // encirclement
    if (Device.dwTimeGlobal > m_next_encircle_tick)
    {
        m_encircle_time = Random.randI(g_pack_attack_run->encircles.x, g_pack_attack_run->encircles.y);
        const Ivector2& again = g_pack_attack_run->encircles_again;
        m_next_encircle_tick = Device.dwTimeGlobal + Random.randI(again.x, again.y);
    }
    else
    {
        m_encircle_time = 0;
    }

    m_encircle_dir = m_intercept;
    CMonsterSquad* squad = monster_squad().get_squad(object);
    if (squad && squad->SquadActive())
    {
        const SSquadCommand& command = squad->GetCommand(object);
        if (command.is(SC_ATTACK))
        {
            m_encircle_dir = command.direction;
        }
    }
    m_encircle_dir.normalize_safe();
    if (!m_encircle_dir.magnitude())
    {
        m_encircle_dir.set(0.f, 0.f, 1.f);
    }
}

void CStateGroupAttackRun::execute()
{
    if (Device.dwTimeGlobal > m_intercept_tick + m_intercept_length)
    {
        m_intercept_tick = Device.dwTimeGlobal;
        m_intercept_length = Random.randI(g_pack_attack_run->aside.x, g_pack_attack_run->aside.y);
        m_intercept.setHP(::Random.randF(M_PI * 2.f), 0);
        m_intercept.normalize_safe();
        if (!magnitude(m_intercept))
        {
            m_intercept.set(0.f, 0.f, 1.f);
        }
    }

    const Fvector enemy_pos = object->EnemyMan.known_position();

    const PackAttackRun& rules = *g_pack_attack_run;
    if (Device.dwTimeGlobal > m_memorized_tick + rules.measured_every)
    {
        m_predicted_vel = (enemy_pos - m_memorized_pos) * (1000.f / (Device.dwTimeGlobal - m_memorized_tick));
        m_predicted_vel.clamp(Fvector().set(rules.fastest, rules.fastest, rules.fastest));

        m_memorized_tick = Device.dwTimeGlobal;
        m_memorized_pos = enemy_pos;
    }

    const SVelocityParam velocity_run = object->move().get_velocity(MonsterMovement::eVelocityParameterRunNormal);

    const float self_vel = velocity_run.velocity.linear;
    const Fvector self_pos = object->Position();

    const Fvector self2enemy = enemy_pos - self_pos;
    const float self2enemy_dist = magnitude(self2enemy);

    const float epsilon = 0.001f;

    float prediction_time = 0;
    if (self_vel > epsilon)
    {
        prediction_time = self2enemy_dist / self_vel;
        if (prediction_time > rules.farthest_ahead)
        {
            prediction_time = rules.farthest_ahead;
        }
    }

    // classify if predicted enemy going to the left or right (viewed from our eyes)
    const Fvector linear_prediction = enemy_pos + m_predicted_vel * prediction_time;
    const Fvector self2linear = linear_prediction - self_pos;
    const bool predicted_left = crossproduct(self2linear, self2enemy).z > 0;

    float h_angle, p_angle;
    self2enemy.getHP(h_angle, p_angle);

    const float angle = self2enemy_dist > epsilon ?
        rules.ahead_share * prediction_time * magnitude(m_predicted_vel) / self2enemy_dist :
        0;

    h_angle = angle_normalize(h_angle + (predicted_left ? +1 : -1) * angle);

    const Fvector radial_prediction = self_pos + Fvector().setHP(h_angle, p_angle).normalize_safe() * self2enemy_dist;

    Fvector target = radial_prediction + m_intercept * self2enemy_dist * rules.aside_share;

    const u32 old_vertex = object->ai_location().level_vertex_id();

    u32 vertex = ai().level_graph().check_position_in_direction(old_vertex, self_pos, target);

    if (!ai().level_graph().valid_vertex_id(vertex))
    {
        target = enemy_pos;
        vertex = object->EnemyMan.known_vertex();
    }

    object->set_action(ACT_RUN);

    object->anim().accel_activate(eAT_Aggressive);
    object->anim().accel_set_braking(false);
    object->path().set_target_point(target, vertex);
    object->path().set_rebuild_time(object->get_attack_rebuild_time());
    object->path().set_use_covers(false);
    object->set_state_sound(MonsterSound::eMonsterSoundAggressive);

    object->path().extrapolate_path(true);

    object->path().set_try_min_time(self2enemy_dist >= rules.fastest_way_from);

    const bool enemy_at_home = object->Home->at_home(enemy_pos);

    if (!enemy_at_home || Device.dwTimeGlobal < time_state_started + m_encircle_time)
    {
        object->path().set_use_dest_orient(true);
        object->path().set_dest_direction(m_encircle_dir);
        object->path().set_try_min_time(false);
    }
    else
    {
        object->path().set_use_dest_orient(false);
    }
}

void CStateGroupAttackRun::finalize()
{
    inherited::finalize();
    object->path().extrapolate_path(false);
}

void CStateGroupAttackRun::critical_finalize()
{
    inherited::critical_finalize();
    object->path().extrapolate_path(false);
}

bool CStateGroupAttackRun::check_completion()
{
    const float m_fDistMin = object->MeleeChecker.get_min_distance();
    const float dist = object->MeleeChecker.distance_to_enemy(object->EnemyMan.get_enemy());

    if (dist < m_fDistMin)
    {
        return true;
    }

    return false;
}

bool CStateGroupAttackRun::check_start_conditions()
{
    const float m_fDistMax = object->MeleeChecker.get_max_distance();
    const float dist = object->MeleeChecker.distance_to_enemy(object->EnemyMan.get_enemy());

    if (dist > m_fDistMax)
    {
        return true;
    }

    return false;
}
