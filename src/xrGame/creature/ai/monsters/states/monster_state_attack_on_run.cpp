#include "StdAfx.h"
#include "creature/ai/monsters/states/monster_state_attack_on_run.h"

#include "xrCore/_vector3d_ext.h"
#include "xrAICore/Navigation/level_graph.h"
#include "base/ai_space.h"
#include "creature/ai/monsters/ai_monster_shared_data.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/control_direction.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/control_path_builder_base.h"
#include "creature/ai/monsters/melee_checker.h"
#include "creature/ai/monsters/monster_beliefs.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/monster_enemy_memory.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "creature/ai/perception/beliefs.h"
#include "Common/world/BodyFrame.h"
#include "object/creature_drive.h"
#include "creature/CustomMonster.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "creature/movement_manager.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "creature/ai/monsters/states/monster_ways.h"
#include "xrCore/Tuning.h"
#include "creature/ai/monsters/states/monster_attack.h"

namespace
{
struct MonsterPassing
{
    float leaps_within, far_times, measured_every, forgotten_after, level_height, passed_within;
    u32 passed_after;
    float leaves_beyond, behind_from, behind_within;
    u32 behind_after;
    float there_within;
    u32 there_after;
    float aside, aside_least, past;
    u32 directions;
    Ivector2 min_time_kept;
    float reach, nearest, strikes_within;
    u32 too_near_after, rebuild, rebuild_striking;
    void Read(const Tuning::Section& in)
    {
        in(leaps_within, "leaps_within");
        in(far_times, "far_times");
        in(measured_every, "measured_every");
        in(forgotten_after, "forgotten_after");
        in(level_height, "level_height");
        in(passed_within, "passed_within");
        in(passed_after, "passed_after");
        in(leaves_beyond, "leaves_beyond");
        in(behind_from, "behind_from");
        in(behind_within, "behind_within");
        in(behind_after, "behind_after");
        in(there_within, "there_within");
        in(there_after, "there_after");
        in(aside, "aside");
        in(aside_least, "aside_least");
        in(past, "past");
        in(directions, "directions", 1, 360);
        in(min_time_kept, "min_time_kept", 0, 1000000);
        in(reach, "reach");
        in(nearest, "nearest");
        in(strikes_within, "strikes_within");
        in(too_near_after, "too_near_after");
        in(rebuild, "rebuild");
        in(rebuild_striking, "rebuild_striking");
    }
};
const Tuning::Table<MonsterPassing> g_monster_passing{"engine_monster_attack_passing"};
} // namespace

void CStateMonsterAttackOnRun::initialize()
{
    inherited::initialize();
    object->m_time_last_attack_success = 0;
    object->path().prepare_builder();

    m_target_vertex = (u32)(-1);
    m_attacking = false;

    m_attack_side = Random.randI(2) ? left : right;
    m_prepare_side_chosen_time = 0;

    m_try_min_time_chosen_time = 0;
    m_try_min_time_period = 0;
    m_can_do_rotation_jump = Random.randI(2);

    m_predicted_enemy_velocity = cr_fvector3(0.f);
    m_last_prediction_time = 0;
    m_last_update_time = 0;

    set_movement_phaze(go_close);
    m_attack_end_time = 0;

    m_is_jumping = object->is_jumping();
    m_reach_old_target = false;
    m_attack_side_chosen_time = 0;
    m_enemy_to_attack = nullptr;

    choose_next_atack_animation();
}

void CStateMonsterAttackOnRun::choose_next_atack_animation()
{
    EMotionAnim animation_types[2] = {eAnimAttackOnRunLeft, eAnimAttackOnRunRight};

    for (int i = 0; i < 2; ++i)
    {
        u32 num_animations = object->anim().get_animation_variants_count(animation_types[i]);
        VERIFY(num_animations > 0);
        m_animation_index[i] = Random.randI(num_animations);
        m_animation_hit_time[i] = object->anim().get_animation_hit_time(animation_types[i], m_animation_index[i]);
    }
}

bool CStateMonsterAttackOnRun::check_control_start_conditions(ControlCom::EControlType type)
{
    if (type == ControlCom::eAntiAim)
    {
        return (m_phaze == go_close) && !m_attacking;
    }

    if (type == ControlCom::eControlRotationJump)
    {
        Fvector const enemy_pos = object->EnemyMan.known_position();
        float const self2enemy_mag = enemy_pos.distance_to(object->Position());

        return m_phaze == go_close && m_can_do_rotation_jump && self2enemy_mag < g_monster_passing->leaps_within;
    }

    return true;
}

void CStateMonsterAttackOnRun::set_movement_phaze(phaze const new_phaze)
{
    m_phaze = new_phaze;
    m_phaze_chosen_time = xr_current_time();
    m_prepare_side_chosen_time = xr_current_time();

    if (m_phaze == go_close)
    {
        m_attack_side_chosen_time = 0; // recalc attack_side
    }
    else if (m_phaze == go_prepare)
    {
        m_go_far_start_point = object->Position();
        m_can_do_rotation_jump = Random.randI(2);
        Fvector const enemy_pos = object->EnemyMan.known_position();
        const CreatureDrive& drive = object->drive();
        Fvector const self2enemy = drive.to_level(enemy_pos - object->Position());
        Fvector const self_dir = drive.to_level(object->Direction());

        bool left_side = ((self2enemy.x * self_dir.z) - (self2enemy.z * self_dir.x)) > 0.f;
        m_prepare_side = left_side ? left : right;
    }
}

void CStateMonsterAttackOnRun::calculate_predicted_enemy_pos()
{
    float const prediction_factor = object->get_attack_on_move_prediction_factor();

    float const epsilon = 0.0001f;
    Fvector const enemy_pos = object->EnemyMan.known_position();
    float const self2enemy_mag = magnitude(enemy_pos - object->Position());
    float const far_radius = object->get_attack_on_move_far_radius();

    if (self2enemy_mag > far_radius * g_monster_passing->far_times)
    {
        m_predicted_enemy_pos = enemy_pos;
        return;
    }

    float const self_velocity = object->movement().speed();
    float const self2enemy_time = self_velocity > epsilon ? self2enemy_mag / self_velocity : 0;

    float const predictiton_delta_sec = (xr_current_time() - m_last_prediction_time) / 1000.f;
    if (predictiton_delta_sec > g_monster_passing->measured_every)
    {
        if (m_last_prediction_time != 0)
        {
            if (predictiton_delta_sec < g_monster_passing->forgotten_after)
            {
                Fvector const move_delta = enemy_pos - m_last_update_enemy_pos;
                m_predicted_enemy_velocity = move_delta / predictiton_delta_sec;
            }
            else
            {
                m_predicted_enemy_velocity = cr_fvector3(0.f);
            }
        }

        m_last_prediction_time = xr_current_time();
        m_last_update_enemy_pos = enemy_pos;
    }

    m_predicted_enemy_pos = enemy_pos + m_predicted_enemy_velocity * self2enemy_time * prediction_factor;

    if (magnitude(m_predicted_enemy_pos - object->Position()) < 0.01f)
    {
        m_predicted_enemy_pos = enemy_pos;

        if (magnitude(m_predicted_enemy_pos - object->Position()) < 0.01f)
        {
            m_predicted_enemy_pos.x += 1.f;
        }
    }
}

void CStateMonsterAttackOnRun::update_aim_side()
{
    CEntityAlive const* const enemy = m_attacking ? m_enemy_to_attack.get() : object->EnemyMan.get_enemy();

    if (!enemy)
        return;

    const CreatureDrive& drive = object->drive();
    Fvector const self_dir = drive.to_level(object->Direction());
    Fvector const self_to_enemy = drive.to_level(object->EnemyMemory.place(*enemy) - object->Position());

    aim_side const new_attack_side = (self_dir.x * self_to_enemy.z - self_dir.z * self_to_enemy.x > 0) ? right : left;

    TTime const update_side_period = (TTime)(object->get_attack_on_move_update_side_period() * 1000);

    if (xr_current_time() > m_attack_side_chosen_time + update_side_period)
    {
        if (m_attack_side == new_attack_side)
            m_attack_side = (new_attack_side == left) ? right : left;
        else
            m_attack_side = new_attack_side;

        m_attack_side_chosen_time = xr_current_time();
    }

    if (m_attacking)
    {
        return;
    }
}

inline bool is_valid_point_to_move(Fvector const& point, u32* out_vertex)
{
    const CLevelGraph& graph = ai().level_graph();
    const float level_height = g_monster_passing->level_height;
    for (const u32 vertex_id : graph.cell_vertices(point))
    {
        if (!graph.spare(vertex_id) && _abs(graph.vertex_plane_y(vertex_id) - point.y) < level_height)
        {
            if (out_vertex)
            {
                *out_vertex = vertex_id;
            }
            return true;
        }
    }

    return false;
}

void CStateMonsterAttackOnRun::update_movement_target()
{
    TTime const max_go_close_time = (TTime)(1000 * object->get_attack_on_move_max_go_close_time());
    float const far_radius = object->get_attack_on_move_far_radius();
    float const attack_radius = object->get_attack_on_move_attack_radius();
    float const prepare_time = object->get_attack_on_move_prepare_time();

    Fvector const enemy_pos = object->EnemyMan.known_position();
    Fvector const self_pos = object->Position();
    Fvector const self2enemy = enemy_pos - self_pos;
    float const self2enemy_mag = self2enemy.magnitude();

    if (self2enemy_mag > far_radius * g_monster_passing->far_times)
    {
        m_target_vertex = object->EnemyMan.known_vertex();
        m_target = ai().level_graph().vertex_position(m_target_vertex);
        m_predicted_enemy_pos = m_target;
        return;
    }

    Fvector const self_dir = Fvector(object->Direction()).normalize();

    const MonsterPassing& passing = *g_monster_passing;
    Fvector self2target;

    Fvector const self2predicted = m_predicted_enemy_pos - self_pos;
    float const self2predicted_mag = self2predicted.magnitude();

    if (m_phaze == go_prepare)
    {
        if (xr_current_time() > m_phaze_chosen_time + prepare_time * 1000)
        {
            set_movement_phaze(go_close);
        }
        else if (self2predicted_mag < passing.passed_within &&
            xr_current_time() > m_phaze_chosen_time + passing.passed_after)
        {
            set_movement_phaze(go_close);
        }
        else if (m_go_far_start_point.distance_to(self_pos) > (far_radius * passing.far_times))
        {
            set_movement_phaze(go_close);
        }
        else if (self2enemy_mag > far_radius + passing.leaves_beyond)
        {
            set_movement_phaze(go_close);
        }
    }
    else if (m_phaze == go_close)
    {
        if (angle_between_vectors(object->Direction(), self2enemy) > deg2rad(passing.behind_from) &&
            self2predicted_mag < passing.behind_within &&
            xr_current_time() > m_phaze_chosen_time + passing.behind_after)
        {
            set_movement_phaze(go_prepare);
        }

        if (xr_current_time() - m_phaze_chosen_time > max_go_close_time)
        {
            set_movement_phaze(go_prepare);
        }
    }

    if (m_reach_old_target)
    {
        self2target = m_target - self_pos;
        if (magnitude(m_target - self_pos) < passing.there_within ||
            xr_current_time() > m_reach_old_target_start_time + passing.there_after)
        {
            m_reach_old_target = false;
            set_movement_phaze(go_prepare);
        }
    }
    else if (m_phaze == go_prepare)
    {
        float const offs_angle =
            _max(deg2rad(passing.aside_least), passing.aside / far_radius) * (m_prepare_side == left ? -1 : +1);

        float const cos_alpha = _cos(offs_angle);
        float const sin_alpha = _sin(offs_angle);

        Fvector const predicted2self = -self2predicted;

        Fvector const predicted2part = cr_fvector3(predicted2self.x * cos_alpha - predicted2self.z * sin_alpha, 0,
            predicted2self.x * sin_alpha + predicted2self.z * cos_alpha);

        Fvector const predicted2target = normalize(predicted2part) * far_radius;
        self2target = self2predicted + predicted2target;
    }
    else if (self2predicted_mag > attack_radius)
    {
        // 90 deg triangle: (self, enemy, attack-point)
        float const dist2atack_point = _sqrt(self2predicted_mag * self2predicted_mag - attack_radius * attack_radius);

        // alpha is the angle between (self, enemy) and (self, attack-point)
        float const cos_alpha = dist2atack_point / self2predicted_mag;
        float const sin_alpha = (attack_radius / self2predicted_mag) * (m_attack_side == right ? -1.f : 1.f);

        Fvector const self2atack_point = cr_fvector3(self2predicted.x * cos_alpha - self2predicted.z * sin_alpha, 0,
            self2predicted.x * sin_alpha + self2predicted.z * cos_alpha);

        float const self2atack_mag = self2atack_point.magnitude();
        float self2target_mag = self2atack_mag + passing.past;
        self2target = normalize(self2atack_point) * self2target_mag;
    }
    else
    {
        Fvector dir2target = Fvector().crossproduct(self2predicted, cr_fvector3(0, 1, 0)).normalize();
        if (self_dir.dotproduct(dir2target) < 0)
        {
            dir2target.invert();
        }

        float const self2target_mag = _sqrt(far_radius * far_radius - self2predicted_mag * self2predicted_mag);
        self2target = normalize(dir2target) * self2target_mag;
    }

    m_target = self_pos + self2target;

    u32 const enemy_vertex = object->EnemyMan.known_vertex();
    Fvector const enemy_vertex_pos = ai().level_graph().vertex_position(enemy_vertex);
    u32 const target_vertex = ai().level_graph().check_position_in_direction(enemy_vertex, enemy_vertex_pos, m_target);

    bool const target_to_enemy_clear = ai().level_graph().valid_vertex_id(target_vertex);

    if ((m_phaze == go_close && !target_to_enemy_clear) || !is_valid_point_to_move(m_target, &m_target_vertex))
    {
        if (m_phaze == go_close)
        {
            m_target_vertex = object->EnemyMan.known_vertex();
            m_target = ai().level_graph().vertex_position(m_target_vertex);
            m_predicted_enemy_pos = m_target;

            if (object->ai_location().level_vertex_id() == m_target_vertex)
                set_movement_phaze(go_prepare);
        }
        else
        {
            select_prepare_fallback_target();
        }
    }
}

void CStateMonsterAttackOnRun::select_prepare_fallback_target()
{
    float const far_radius = object->get_attack_on_move_far_radius();
    Fvector const enemy_pos = object->EnemyMan.known_position();

    u32 const move_scan_points = g_monster_passing->directions;
    float const move_scan_angle = deg2rad(360.f) / float(move_scan_points);

    for (u32 index = 0; index < move_scan_points; ++index)
    {
        float const angle = move_scan_angle * index;
        Fvector const scan_point = enemy_pos + rotate_point(Fvector().set(far_radius, 0, 0), angle);

        if (is_valid_point_to_move(scan_point, &m_target_vertex))
        {
            m_target = scan_point;
            return;
        }
    }

    m_target_vertex = object->EnemyMan.known_vertex();
    m_target = ai().level_graph().vertex_position(m_target_vertex);
}

void CStateMonsterAttackOnRun::update_try_min_time()
{
    if (xr_current_time() > m_try_min_time_chosen_time + m_try_min_time_period)
    {
        m_try_min_time_chosen_time = xr_current_time();
        m_try_min_time_period = Random.randI(g_monster_passing->min_time_kept.x, g_monster_passing->min_time_kept.y);
        m_try_min_time = Random.randI(2);
    }
}

void CStateMonsterAttackOnRun::update_attack()
{
    if (m_attacking)
    {
        if (xr_current_time() > m_attack_end_time)
        {
            choose_next_atack_animation();
            m_attacking = false;

            // set_movement_phaze				(go_prepare);

            EMotionAnim override_animation = object->anim().get_override_animation();
            if (override_animation == eAnimAttackOnRunLeft || override_animation == eAnimAttackOnRunRight)
            {
                object->anim().clear_override_animation();
            }
        }
    }
    else if (!m_is_jumping && !object->anim().has_override_animation() && m_phaze == go_close)
    {
        CEntityAlive const* const main_enemy = object->EnemyMan.get_enemy();
        m_enemy_to_attack = main_enemy;

        const MonsterPassing& passing = *g_monster_passing;
        bool can_attack = false;
        for (const Perception::Belief& belief : object->EnemyMemory.beliefs())
        {
            CEntityAlive const* const enemy = MonsterBeliefs::creature(belief);
            if (!enemy)
                continue;
            Fvector const enemy_pos =
                enemy == main_enemy ? m_predicted_enemy_pos : object->EnemyMemory.place(*enemy);

            float velocity = object->movement().speed();
            const BodyFrame frame = object->drive().frame();
            const Fvector self_to_enemy_xz = frame.flat(enemy_pos - object->Position());
            float const current_atack_dist = magnitude(self_to_enemy_xz);

            float const prepare_atack_dist = m_animation_hit_time[m_attack_side] * velocity;
            float const melee_max_distance = object->MeleeChecker.get_max_distance();
            float const melee_min_distance = object->MeleeChecker.get_min_distance();

            float const allowed_atack_distance = (prepare_atack_dist + melee_max_distance) * passing.reach;
            float const disallowed_atack_distance =
                (prepare_atack_dist + melee_min_distance * passing.nearest) * passing.reach;

            const Fvector self_direction_xz = frame.flat(object->Direction());
            float const attack_angle = angle_between_vectors(self_to_enemy_xz, self_direction_xz);

            bool const good_attack_angle = attack_angle < deg2rad(passing.strikes_within);

            bool const good_attack_dist =
                current_atack_dist < allowed_atack_distance && current_atack_dist > disallowed_atack_distance;

            if (current_atack_dist < disallowed_atack_distance && m_phaze == go_close &&
                xr_current_time() > m_phaze_chosen_time + passing.too_near_after && enemy == main_enemy)
            {
                set_movement_phaze(go_prepare);
            }

            if (good_attack_angle && good_attack_dist)
            {
                can_attack = true;
                m_enemy_to_attack = enemy;
                break;
            }
        }

        if (can_attack)
        {
            object->on_attack_on_run_hit();
            m_attacking = true;
            m_reach_old_target = true;
            m_reach_old_target_start_time = xr_current_time();

            update_aim_side();

            float attack_animation_length = 0;
            MotionID motion;
            EMotionAnim const anim = m_attack_side == left ? eAnimAttackOnRunLeft : eAnimAttackOnRunRight;

            [[maybe_unused]]
            bool const got_animation_info = object->anim().get_animation_info(
                anim, m_animation_index[m_attack_side], motion, attack_animation_length);

            VERIFY(got_animation_info);

            m_attack_end_time = xr_current_time() + TTime(1000 * attack_animation_length);
            object->anim().set_override_animation(anim, m_animation_index[m_attack_side]);
        }
    }

    if (m_is_jumping && !object->is_jumping())
    {
        set_movement_phaze(go_prepare);
    }

    m_is_jumping = object->is_jumping();
}

void CStateMonsterAttackOnRun::execute()
{
    calculate_predicted_enemy_pos();
    update_movement_target();
    update_try_min_time();
    update_attack();
    update_aim_side();

    object->set_action(ACT_RUN);

    object->anim().accel_activate(eAT_Aggressive);
    object->anim().accel_set_braking(false);

    object->path().set_target_point(m_target, m_target_vertex);
    object->path().set_rebuild_time(m_attacking ? g_monster_passing->rebuild_striking : g_monster_passing->rebuild);

    object->path().set_use_covers();
    const WayCovers& covers = *g_way_covers;
    object->path().set_cover_params(
        g_monster_ways->close_cover_from, covers.cover_away.y, covers.cover_deviation, covers.cover_radius);

    object->path().set_try_min_time(m_phaze == go_close);

    object->set_state_sound(MonsterSound::eMonsterSoundAggressive);
    object->path().extrapolate_path(true);

    object->path().set_use_dest_orient(false);

}

void CStateMonsterAttackOnRun::finalize()
{
    object->anim().set_override_animation();
    inherited::finalize();
}

void CStateMonsterAttackOnRun::critical_finalize()
{
    object->anim().set_override_animation();
    inherited::critical_finalize();
}

bool CStateMonsterAttackOnRun::check_start_conditions()
{
    const float dist = object->MeleeChecker.distance_to_enemy(object->EnemyMan.get_enemy());

    if (dist > object->db().m_run_attack_start_dist)
    {
        return false;
    }
    if (dist < object->MeleeChecker.get_min_distance())
    {
        return false;
    }

    // check angle
    if (!object->control().direction().is_face_target(
            object->EnemyMan.known_position(), deg(g_monster_attack->run_attack_within)))
    {
        return false;
    }

    return true;
}

bool CStateMonsterAttackOnRun::check_completion()
{
    return false;
}
