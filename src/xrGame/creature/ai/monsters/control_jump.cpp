#include "StdAfx.h"
#include "creature/ai/monsters/control_jump.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_manager.h"
#include "object/PHMovementControl.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "object/Level.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/control_movement_base.h"
#include "creature/ai/monsters/control_path_builder_base.h"
#include "base/ai/monsters/monster_velocity_space.h"
#include "base/ai_space.h"
#include "xrAICore/Navigation/level_graph.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "object/CharacterPhysicsSupport.h"

#include "level/trajectories.h"
#include "xrPhysics/PHCharacter.h"
#include "xrCore/_vector3d_ext.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/ai_monster_utils.h"
#include "creature/ai/monsters/control_animation.h"
#include "creature/ai/monsters/control_direction.h"
#include "creature/ai/monsters/control_movement.h"
#include "creature/ai/monsters/control_path_builder.h"
#include "Common/world/BodyFrame.h"
#include "object/creature_drive.h"
#include "creature/CustomMonster.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "creature/movement_manager.h"
#include "level/restricted_object.h"
#include "xrCDB/xr_area.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrEngine/IGame_Level.h"
#include "xrNav/Leap.h"
#include "xrNav/Path.h"
#include "xrCore/Tuning.h"

#include <algorithm>

namespace
{
// configs\engine\beast_leap.ltx
struct LeapMeasure
{
    std::array<float, 3> body;
    float carried_at, short_of, unchecked_within;
    Ivector2 hurried_cut; // parts, out of how many
    float hurried_from, landed_within, hangs_below, under_within;

    void Read(const Tuning::Section& in)
    {
        in(body, "body");
        in(carried_at, "carried_at");
        in(short_of, "short_of");
        in(unchecked_within, "unchecked_within");
        in(hurried_cut, "hurried_cut", 1, 100);
        in(hurried_from, "hurried_from");
        in(landed_within, "landed_within");
        in(hangs_below, "hangs_below");
        in(under_within, "under_within");
    }
};
const Tuning::Table<LeapMeasure> g_leap{"engine_beast_leap"};

struct AirControl
{
    float air_control;
    void Read(const Tuning::Section& in) { in(air_control, "air_control"); }
};
const Tuning::Table<AirControl> g_air{"engine_beast_leap_aim"};
} // namespace

void CControlJump::reinit()
{
    inherited::reinit();

    m_time_started = 0;
    m_time_next_allowed = 0;
}

void CControlJump::load(LPCSTR section)
{
    m_delay_after_jump = pSettings->r_u32(section, "jump_delay");
    m_jump_factor = pSettings->r_float(section, "jump_factor");
    m_trace_ground_range = pSettings->r_float(section, "jump_ground_trace_range");
    m_hit_trace_range = pSettings->r_float(section, "jump_hit_trace_range");
    m_build_line_distance = pSettings->r_float(section, "jump_build_line_distance");
    m_min_distance = pSettings->r_float(section, "jump_min_distance");
    m_max_distance = pSettings->r_float(section, "jump_max_distance");
    m_max_angle = pSettings->r_float(section, "jump_max_angle");
    m_max_height = pSettings->r_float(section, "jump_max_height");

    m_auto_aim_factor = 0.f;

    if (pSettings->line_exist(section, "jump_auto_aim_factor"))
        m_auto_aim_factor = pSettings->r_float(section, "jump_auto_aim_factor");
}

bool CControlJump::check_start_conditions()
{
    if (!m_data.state_glide.motion.valid() || is_active())
        return false;
    if (m_man->is_captured_pure())
        return false;

    return true;
}

void CControlJump::activate()
{
    m_man->capture_pure(this);
    m_man->subscribe(this, ControlCom::eventAnimationEnd);
    m_man->subscribe(this, ControlCom::eventAnimationStart);

    if (!m_data.flags.test(SControlJumpData::eDontUseVelocityBounce))
    {
        m_man->subscribe(this, ControlCom::eventVelocityBounce);
        m_data.flags.set(SControlJumpData::eDontUseVelocityBounce, false);
    }

    if (m_data.target_object && !m_data.flags.test(SControlJumpData::eUseTargetPosition))
    {
        start_jump(get_target(m_data.target_object));
    }
    else
    {
        m_data.flags.set(SControlJumpData::eUseTargetPosition, false);
        start_jump(m_data.target_position);
    }
}

void CControlJump::on_release()
{
    m_man->unlock(this, ControlCom::eControlPath);

    SControlDirectionData* ctrl_data_dir = (SControlDirectionData*)m_man->data(this, ControlCom::eControlDir);
    VERIFY(ctrl_data_dir);
    ctrl_data_dir->linear_dependency = true;

    m_man->release_pure(this);
    m_man->unsubscribe(this, ControlCom::eventVelocityBounce);
    m_man->unsubscribe(this, ControlCom::eventAnimationEnd);
    m_man->unsubscribe(this, ControlCom::eventAnimationStart);

    if (m_data.target_object && m_data.flags.test(SControlJumpData::eUseAutoAim))
    {
        m_object->character_physics_support()->movement()->PHCharacter()->SetAirControlFactor(0.f);
    }

    m_data.flags.set(SControlJumpData::eUseAutoAim, false);

    end_flight();
    m_object->path().prepare_builder();
    m_object->set_ignore_collision_hit(false);
}

//////////////////////////////////////////////////////////////////////////
// Start jump
//////////////////////////////////////////////////////////////////////////
void CControlJump::start_jump(const Fvector& point)
{
    // initialize internals
    m_last_time_added_impulse = 0;
    m_velocity_bounced = false;
    m_object_hitted = false;
    m_front.drop();
    m_nearest = flt_max;

    m_target_position = point;
    m_blend_speed = -1.f;

    m_jump_start_pos = m_object->Position();
    m_time_started = 0;
    m_jump_time = 0;

    // ignore collision hit when object is landing
    m_object->set_ignore_collision_hit(true);

    // select correct state
    if (is_flag(SControlJumpData::ePrepareSkip))
    {
        m_anim_state_current = eStateGlide;
        m_anim_state_prev = eStatePrepare;

        m_man->path_stop(this);
        m_man->move_stop(this);
    }
    else
    {
        // check if can prepare in move
        bool prepared = false;

        if (is_flag(SControlJumpData::ePrepareInMove))
        {
            // get animation time
            float time = m_man->animation().motion_time(m_data.state_prepare_in_move.motion, m_object->Visual());
            // set acceleration and velocity
            SVelocityParam& vel = m_object->move().get_velocity(m_data.state_prepare_in_move.velocity_mask);
            float dist = time * vel.velocity.linear;

            // check nodes in direction
            Fvector target_point;
            target_point.mad(m_object->Position(), m_object->Direction(), dist);
            if (m_man->path_builder().accessible(target_point))
            {
                // нода в прямой видимости?
                m_man->path_builder().restrictions().add_border(m_object->Position(), target_point);
                u32 node = ai().level_graph().check_position_in_direction(
                    m_object->ai_location().level_vertex_id(), m_object->Position(), target_point);
                m_man->path_builder().restrictions().remove_border();

                if (ai().level_graph().valid_vertex_id(node) && m_man->path_builder().accessible(node))
                    prepared = true;
            }

            // node is checked, so try to build path
            if (prepared)
            {
                if (m_man->build_path_line(this, target_point, u32(-1),
                        m_data.state_prepare_in_move.velocity_mask | MonsterMovement::eVelocityParameterStand))
                {
                    //---------------------------------------------------------------------------------------------------
                    // set path params
                    SControlPathBuilderData* ctrl_path =
                        (SControlPathBuilderData*)m_man->data(this, ControlCom::eControlPath);
                    VERIFY(ctrl_path);
                    ctrl_path->enable = true;

                    m_man->lock(this, ControlCom::eControlPath);
                    //---------------------------------------------------------------------------------------------------

                    m_anim_state_current = eStatePrepareInMove;
                    m_anim_state_prev = eStateNone;

                    m_man->dir_stop(this);
                }
                else
                {
                    prepared = false;
                }
            }
        }

        // if cannot perform prepare in move
        if (!prepared)
        {
            VERIFY(m_data.state_prepare.motion.valid() || is_flag(SControlJumpData::eGlideOnPrepareFailed));

            if (m_data.state_prepare.motion.valid())
            {
                m_anim_state_current = eStatePrepare;
                m_anim_state_prev = eStateNone;

                m_man->path_stop(this);
                m_man->move_stop(this);
            }
            else
            {
                m_anim_state_current = eStateGlide;
                m_anim_state_prev = eStatePrepare;
            }
        }
    }

    select_next_anim_state();
}

//////////////////////////////////////////////////////////////////////////
// Animation startup
//////////////////////////////////////////////////////////////////////////
void CControlJump::select_next_anim_state()
{
    if (m_anim_state_current == eStateNone)
    {
        stop();
        return;
    }
    // check gliding state
    if ((m_anim_state_current == eStateGlide) && (m_anim_state_prev == eStateGlide))
        if (is_flag(SControlJumpData::eGlidePlayAnimOnce))
            return;

    //---------------------------------------------------------------------------------------------------
    // start new animation
    SControlAnimationData* ctrl_data = (SControlAnimationData*)m_man->data(this, ControlCom::eControlAnimation);
    VERIFY(ctrl_data);
    ctrl_data->global.actual = false;

    switch (m_anim_state_current)
    {
    case eStatePrepare: ctrl_data->global.set_motion(m_data.state_prepare.motion); break;
    case eStatePrepareInMove: ctrl_data->global.set_motion(m_data.state_prepare_in_move.motion); break;
    case eStateGlide: ctrl_data->global.set_motion(m_data.state_glide.motion); break;
    case eStateGround: ctrl_data->global.set_motion(m_data.state_ground.motion); break;
    default: NODEFAULT;
    }

    //---------------------------------------------------------------------------------------------------
    // switch state if needed
    m_anim_state_prev = m_anim_state_current;

    if (m_anim_state_current != eStateGlide)
    {
        if (m_anim_state_current != eStatePrepare)
            m_anim_state_current = EStateAnimJump(m_anim_state_current + 1);
        else
            m_anim_state_current = eStateGlide;
    }

    if (in_auto_aim())
        m_object->character_physics_support()->movement()->PHCharacter()->SetAirControlFactor(
            g_air->air_control * m_auto_aim_factor);
}

float CControlJump::relative_time()
{
    float time = ((Device.dwTimeGlobal - m_time_started) / 1000.f) / m_jump_time;
    if (time > 1.f)
        time = 1.f;

    return time;
}

bool CControlJump::in_auto_aim()
{
    if (!m_data.target_object)
        return false;

    if (!m_data.flags.test(SControlJumpData::eUseAutoAim))
        return false;

    if (!m_auto_aim_factor)
        return false;

    if (m_anim_state_prev != eStateGlide)
        return false;

    return true;
}

//////////////////////////////////////////////////////////////////////////
// Frame update jump state
//////////////////////////////////////////////////////////////////////////
void CControlJump::update_frame()
{
    // check if all jump stages are ended
    if (m_velocity_bounced && m_man->path_builder().is_path_end(g_leap->landed_within))
    {
        stop();
        return;
    }

    if (m_anim_state_current == eStateGlide && in_auto_aim())
    {
        // set angular speed in exclusive force mode
        SControlDirectionData* ctrl_data_dir = (SControlDirectionData*)m_man->data(this, ControlCom::eControlDir);
        VERIFY(ctrl_data_dir);

        ctrl_data_dir->heading.target_angle = m_man->direction().angle_to_target(m_data.target_object->Position());

        float cur_yaw, target_yaw;
        m_man->direction().get_heading(cur_yaw, target_yaw);
        ctrl_data_dir->heading.target_speed = angle_difference(cur_yaw, target_yaw) / m_jump_time;
        ctrl_data_dir->linear_dependency = false;

        // 		ctrl_data->set_speed	(m_man->animation().current_blend()->timeTotal /
        // m_man->animation().current_blend()->speed / m_jump_time);
    }

    hit_test();

    // set velocity from path if we are on it
    if (m_man->path_builder().is_moving_on_path())
    {
        //---------------------------------------------------------------------------------------------------------------------------------
        // Set Velocity from path
        //---------------------------------------------------------------------------------------------------------------------------------
        SControlMovementData* ctrl_move = (SControlMovementData*)m_man->data(this, ControlCom::eControlMovement);
        VERIFY(ctrl_move);

        ctrl_move->velocity_target = m_object->move().get_velocity_from_path();
        ctrl_move->acc = flt_max;
        //---------------------------------------------------------------------------------------------------------------------------------
    }

    // check if we landed
    if (is_on_the_ground())
        grounding();
}

//////////////////////////////////////////////////////////////////////////
// Trace ground to check if we have already landed
//////////////////////////////////////////////////////////////////////////
bool CControlJump::is_on_the_ground()
{
    if (m_time_started == 0)
        return false;
    if (m_time_started + (m_jump_time * 1000) > time())
        return false;

    const Fvector direction = Fvector().sub(Fvector{}, m_object->drive().frame().up);
    Fvector trace_from;
    m_object->Center(trace_from);

    collide::rq_result l_rq;

    bool on_the_ground = false;
    if (Level().ObjectSpace.RayPick(trace_from, direction, m_trace_ground_range, collide::rqtStatic, l_rq, m_object))
    {
        if (l_rq.range < m_trace_ground_range)
            on_the_ground = true;
    }
    return (on_the_ground);
}

//////////////////////////////////////////////////////////////////////////
//
//////////////////////////////////////////////////////////////////////////

void CControlJump::grounding()
{
    if ((m_data.state_ground.velocity_mask == u32(-1)) || is_flag(SControlJumpData::eGroundSkip) ||
        !m_data.state_ground.motion.valid())
    {
        stop();
        return;
    }

    Fvector target_position;
    target_position.mad(m_object->Position(), m_object->Direction(), m_build_line_distance);

    if (!m_man->build_path_line(this, target_position, u32(-1),
            m_data.state_ground.velocity_mask | MonsterMovement::eVelocityParameterStand))
    {
        stop();
    }
    else
    {
        SControlPathBuilderData* ctrl_path = (SControlPathBuilderData*)m_man->data(this, ControlCom::eControlPath);
        VERIFY(ctrl_path);
        ctrl_path->enable = true;
        m_man->lock(this, ControlCom::eControlPath);

        // lock dir
        m_man->dir_stop(this);

        end_flight();
        m_time_started = 0;
        m_jump_time = 0;
        m_anim_state_current = eStateGround;
        select_next_anim_state();
    }
}

void CControlJump::stop() { m_man->notify(ControlCom::eventJumpEnd, nullptr); }
//////////////////////////////////////////////////////////////////////////
// Get target point in world space
Fvector CControlJump::get_target(IGameObject* obj)
{
    u16 bone_id = smart_cast<IKinematics*>(obj->Visual())->LL_GetBoneRoot();
    CBoneInstance& bone = smart_cast<IKinematics*>(obj->Visual())->LL_GetBoneInstance(bone_id);

    Fmatrix global_transform;
    global_transform.mul(obj->XFORM(), bone.mTransform);

    if (m_object->m_monster_type == CBaseMonster::eMonsterTypeOutdoor)
        return (predict_position(obj, global_transform.c));
    else
        return (global_transform.c);
}

std::optional<Nav::Leap> CControlJump::leap_to(Fvector const& target, bool const check_force_factor)
{
    // выполнить прыжок в соответствии с делителем времени
    return m_object->drive().leap_to(
        target, check_force_factor && m_data.force_factor > 0 ? m_data.force_factor : m_jump_factor);
}

void CControlJump::on_event(ControlCom::EEventType type, ControlCom::IEventData* data)
{
    if (type == ControlCom::eventVelocityBounce)
    {
        SEventVelocityBounce* event_data = (SEventVelocityBounce*)data;
        // !TEMP!
        if ((event_data->m_ratio < 0) && !m_velocity_bounced && (m_jump_time != 0))
        {
            // It may be the victim it has run into: the way to him is looked at before the leap ends.
            hit_test();
            if (is_on_the_ground())
            {
                m_velocity_bounced = true;
                grounding();
            }
            else
            {
                stop();
            }
        }
    }
    else if (type == ControlCom::eventAnimationEnd)
    {
        select_next_anim_state();
    }
    else if (type == ControlCom::eventAnimationStart)
    {
        // start new animation
        SControlAnimationData* ctrl_data = (SControlAnimationData*)m_man->data(this, ControlCom::eControlAnimation);
        VERIFY(ctrl_data);

        if ((m_anim_state_current == eStateGlide) && (m_anim_state_prev == eStateGlide))
        {
            //---------------------------------------------------------------------------------
            // start jump here
            //---------------------------------------------------------------------------------
            const std::optional<Nav::Leap> leap = leap_to(m_target_position, true);
            if (!leap)
            {
                stop();
                return;
            }
            m_jump_time = leap->duration();
            m_object->drive().leap(*leap);
            m_time_started = time();
            m_time_next_allowed = m_time_started + m_delay_after_jump;
            //---------------------------------------------------------------------------------

            // set angular speed in exclusive force mode
            SControlDirectionData* ctrl_data_dir = (SControlDirectionData*)m_man->data(this, ControlCom::eControlDir);
            VERIFY(ctrl_data_dir);

            if (!m_data.flags.test(SControlJumpData::eUseAutoAim) || !m_data.target_object)
            {
                ctrl_data_dir->heading.target_angle = m_man->direction().angle_to_target(m_target_position);
            }

            float cur_yaw, target_yaw;
            m_man->direction().get_heading(cur_yaw, target_yaw);
            ctrl_data_dir->heading.target_speed = angle_difference(cur_yaw, target_yaw) / m_jump_time;
            ctrl_data_dir->linear_dependency = false;
            //---------------------------------------------------------------------------------

            ctrl_data->set_speed(m_man->animation().current_blend()->timeTotal /
                m_man->animation().current_blend()->speed / m_jump_time);
        }
        else
            ctrl_data->set_speed(-1.f);
    }
}

void CControlJump::hit_test()
{
    if (m_object_hitted || !m_data.target_object)
        return;

    // Neither what it does before the leap nor what it does after it hurts, whatever the clips show.
    const CEntityAlive* const victim = smart_cast<CEntityAlive*>(m_data.target_object.get());
    const SupportKind bears = m_object->drive().frame().support;
    const bool in_air = bears == SupportKind::None || bears == SupportKind::Air;
    // The frame it comes down in still holds the end of its flight.
    if (!victim || !flies() || !m_time_started || (!in_air && !m_front.follows()))
    {
        m_front.drop();
        return;
    }

    StrikeJudge& strikes = m_man->animation().strikes();
    const float gap = m_front.comes(*m_object, strikes.ends(), *victim);
    m_nearest = std::min(m_nearest, gap);
    if (!in_air)
        m_front.drop();
    if (gap > strike::measure->tolerance || victim->Position().distance_to(m_object->Position()) > m_hit_trace_range ||
        !strikes.reaches(*victim))
        return;

    m_object_hitted = true;
    judged(true);
    m_object->HitEntityInJump(victim);
}

void CControlJump::end_flight()
{
    if (!m_object_hitted && m_nearest < flt_max)
        judged(false);
    m_nearest = flt_max;
}

void CControlJump::judged(const bool hits)
{
    const BlendRef blend = m_man->animation().current_blend();
    strike::put_down(*m_object, m_data.state_glide.motion,
        blend && blend->motionID == m_data.state_glide.motion ? blend->timeCurrent / blend->timeTotal : 1.f, m_nearest,
        hits);
}

bool CControlJump::can_jump(IGameObject* target)
{
    const bool aggressive_jump = m_object->can_use_agressive_jump(target);
    Fvector target_position;
    target->Center(target_position);

    return can_jump(target_position, aggressive_jump);
}

bool CControlJump::jump_intersect_geometry(Fvector const& target, IGameObject* const ignored_object)
{
    const std::optional<Nav::Leap> leap = leap_to(target, false);
    if (!leap)
        return true;

    Fvector collide_position;
    collide::rq_results temp_rq_results;
    xr_vector<trajectory_pick>* pass_jump_picks = nullptr;
    xr_vector<Fvector>* pass_collide_tris = nullptr;

    const LeapMeasure& measure = *g_leap;
    Fvector const sizes = {measure.body[0], measure.body[1], measure.body[2]};

    Fvector const start_to_target = target - m_object->Position();
    if (magnitude(start_to_target) < measure.unchecked_within)
        return false;

    Fvector const traj_start = Fvector().mad(m_object->Position(), leap->from().up, measure.carried_at);
    Fvector const traj_target =
        Fvector().mad(target, leap->to().up, measure.carried_at) - (normalize(start_to_target) * measure.short_of);

    if (trajectory_intersects_geometry(leap->duration(), traj_start, traj_target, leap->velocity(0.f), collide_position,
            m_object, ignored_object, temp_rq_results, pass_jump_picks, pass_collide_tris, sizes))
    {
        return true;
    }

    return false;
}

bool CControlJump::can_jump(Fvector const& target, bool const aggressive_jump)
{
    if (m_time_next_allowed != 0)
    {
        // in aggressive mode we can jump after a part of m_delay_after_jump
        const Ivector2& cut = g_leap->hurried_cut;
        if (m_time_next_allowed - (int)aggressive_jump * (cut.x * m_delay_after_jump / cut.y) > Device.dwTimeGlobal)
        {
            return false;
        }
    }

    if (!m_object->movement().restrictions().accessible(target))
        return false;

    Fvector source_position = m_object->Position();
    Fvector target_position = target;

    // проверка на dist
    float dist = source_position.distance_to(target_position);

    // in aggressive mode we can jump from nearer
    const float test_min_distance = aggressive_jump ? std::min(g_leap->hurried_from, m_min_distance) : m_min_distance;
    if ((dist < test_min_distance) || (dist > m_max_distance))
        return false;

    // получить вектор направления и его мир угол
    float dir_yaw = m_man->direction().angle_to_target(target_position);

    // проверка на angle
    float yaw_current, yaw_target;
    m_object->control().direction().get_heading(yaw_current, yaw_target);

    // Who hangs on a wall or a ceiling lets go of it: what is right under him is ahead of him whichever way he looks.
    const BodyFrame frame = m_object->drive().frame();
    const Fvector way = Fvector().sub(target_position, source_position);
    const bool hangs = frame.up.y < g_leap->hangs_below;
    const bool under = hangs && frame.flat(way).magnitude() < g_leap->under_within * frame.height(way);
    if (!under && angle_difference(yaw_current, dir_yaw) > m_max_angle)
        return false;

    // check if target on the same floor etc
    if (way.y > m_max_height || (!hangs && -way.y > m_max_height))
        return false;

    if (!leap_to(target_position, false))
        return false;

    // проверка prepare
    if (!is_flag(SControlJumpData::ePrepareSkip) && !is_flag(SControlJumpData::eGlideOnPrepareFailed))
    {
        if (!is_flag(SControlJumpData::ePrepareInMove))
        {
            VERIFY(m_data.state_prepare.motion.valid());
        }
        else
        {
            VERIFY(m_data.state_prepare_in_move.motion.valid());
            VERIFY(m_data.state_prepare_in_move.velocity_mask != u32(-1));

            // try to trace distance according to prepare animation
            bool good_trace_res = false;

            // get animation time
            float time = m_man->animation().motion_time(m_data.state_prepare_in_move.motion, m_object->Visual());
            // set acceleration and velocity
            SVelocityParam& vel = m_object->move().get_velocity(m_data.state_prepare_in_move.velocity_mask);
            float dist = time * vel.velocity.linear;

            // check nodes in direction
            Fvector target_point;
            target_point.mad(m_object->Position(), m_object->Direction(), dist);

            if (m_man->path_builder().accessible(target_point))
            {
                // нода в прямой видимости?
                m_man->path_builder().restrictions().add_border(m_object->Position(), target_point);
                u32 node = ai().level_graph().check_position_in_direction(
                    m_object->ai_location().level_vertex_id(), m_object->Position(), target_point);
                m_man->path_builder().restrictions().remove_border();

                if (ai().level_graph().valid_vertex_id(node) && m_man->path_builder().accessible(node))
                    good_trace_res = true;
            }

            if (!good_trace_res)
            {
                // cannot prepare in move, so check if can prepare in stand state
                if (!m_data.state_prepare.motion.valid())
                    return false;
            }
        }
    }

    return true;
}

Fvector CControlJump::predict_position(IGameObject* obj, const Fvector& pos) { return pos; }
