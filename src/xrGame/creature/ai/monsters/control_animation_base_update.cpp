#include "StdAfx.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/control_direction_base.h"
#include "creature/ai/monsters/control_movement_base.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/beast_gait.h"
#include "object/CharacterPhysicsSupport.h"
#include "object/PHMovementControl.h"
#include "creature/detail_path_manager.h"
#include "base/ai/monsters/monster_velocity_space.h"
#include "creature/ai/monsters/control_path_builder_base.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/ai_monster_utils.h"
#include "creature/ai/monsters/control_com_defs.h"
#include "creature/ai/monsters/control_combase.h"
#include "creature/ai/monsters/control_direction.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/control_movement.h"
#include "creature/ai/monsters/control_path_builder.h"
#include "creature/ai/monsters/motion_set.h"
#include "creature/CustomMonster.h"
#include "base/detail_path_manager_space.h"
#include "object/GameObject.h"
#include "creature/movement_manager.h"
#include "object/creature_drive.h"
#include "xrCore/Tuning.h"
#include "xrNav/Path.h"

#include <utility>

namespace
{
// configs\engine\beast_gait.ltx
struct Turns
{
    float begins_at, ends_at; // degrees
    float goes_at_once, turns_first; // degrees
    float standing, going;
    float turns_longest;

    void Read(const Tuning::Section& in)
    {
        in(begins_at, "begins_at");
        in(ends_at, "ends_at");
        in(goes_at_once, "goes_at_once");
        in(turns_first, "turns_first");
        in(standing, "standing");
        in(going, "going");
        in(turns_longest, "turns_longest");
    }
};
const Tuning::Table<Turns> g_turns{"engine_beast_turn"};

struct Held
{
    float still, still_share;
    float moves, moves_share;
    float patience;
    float stops_short;

    void Read(const Tuning::Section& in)
    {
        in(still, "still");
        in(still_share, "still_share");
        in(moves, "moves");
        in(moves_share, "moves_share");
        in(patience, "patience");
        in(stops_short, "stops_short");
    }
};
const Tuning::Table<Held> g_held{"engine_beast_held"};

struct Changes
{
    float seen_in;
    void Read(const Tuning::Section& in) { in(seen_in, "seen_in"); }
};
const Tuning::Table<Changes> g_changes{"engine_beast_motion"};

struct Bounce
{
    float speed_bounce;
    void Read(const Tuning::Section& in) { in(speed_bounce, "speed_bounce"); }
};
const Tuning::Table<Bounce> g_bounce{"engine_beast_body"};
} // namespace

void CControlAnimationBase::update_frame()
{
    const float seconds = m_object->client_update_fdelta();
    if (m_visual != m_object->Visual())
        take_model();
    measure_body(seconds);

    update();
    keep_round(seconds);
    bend_body(seconds);

    // raise event on velocity bounce
    CheckVelocityBounce();
}

void CControlAnimationBase::update()
{
    if (m_state_attack)
        return;

    // Установка Yaw
    if (goes_its_way())
        m_object->dir().use_path_direction(((spec_params & ASP_MOVE_BKWD) == ASP_MOVE_BKWD));

    SelectAnimation();
    SelectVelocities();

    // применить
    const bool anew = std::exchange(m_strike_over, false);
    if (anew || prev_motion != cur_anim_info().get_motion())
    {
        prev_motion = cur_anim_info().get_motion();
        select_animation(anew);
    }
}

void CControlAnimationBase::clear_override_animation()
{
    m_override_animation = eAnimUndefined;
    m_override_animation_index = (u32)-1;
}

void CControlAnimationBase::set_override_animation(EMotionAnim anim, u32 index)
{
    if (m_override_animation == anim)
        return;

    if (anim != eAnimUndefined)
    {
        VERIFY2(m_override_animation == eAnimUndefined, "animation already overriden, call clear_override_animation");
    }

    m_override_animation = anim;
    m_override_animation_index = index;
}

void CControlAnimationBase::set_override_animation(pcstr name)
{
    for (u32 anim_type = 0; anim_type < m_anim_storage.size(); ++anim_type)
    {
        SAnimItem const* const anim_item = m_anim_storage[anim_type];

        if (!anim_item)
            continue;

        pcstr anim_name = anim_item->target_name.c_str();
        if (strstr(name, anim_name ? anim_name : "") == name)
        {
            pcstr const anim_index_string = name + anim_item->target_name.size();

            u32 anim_index = 0;
            scan(anim_index_string, anim_index);
            set_override_animation((EMotionAnim)anim_type, anim_index);

            return;
        }
    }

    Msg("! [%s] the creature has no motion \"%s\"", m_object->cNameSect().c_str(), name);
}

//////////////////////////////////////////////////////////////////////////
// SelectAnimation
// In:	path, target_yaw, m_tAction
// Out:	установить анимацию в cur_anim_info().motion
void CControlAnimationBase::SelectAnimation()
{
    m_strikes = every_strike;
    m_turns_running = false;

    // Lain: added
    if (m_override_animation != eAnimUndefined)
    {
        SetCurAnim(m_override_animation);
        m_asked = m_override_animation;
        return;
    }

    EAction action = m_tAction;

    if (goes_its_way())
        action = m_object->control().path_builder().waits() ? ACT_STAND_IDLE : VelocityIndex2Action(way_gait());

    cur_anim_info().set_motion(motion_of(action));

    m_object->CheckSpecParams(spec_params);

    m_asked = cur_anim_info().get_motion();
    if (!m_held_back && prev_motion != m_asked && CheckTransition(prev_motion, m_asked))
        return;

    CheckReplacedAnim();
    turn_running();

    m_asked = cur_anim_info().get_motion();
    if (m_asked == eAnimAttack)
    {
        if (may_strike())
            return;
        SetCurAnim(eAnimStandIdle);
        m_asked = eAnimStandIdle;
    }
    else if (m_held_back && !IsStandCurAnim())
        SetCurAnim(eAnimStandIdle);

    SetTurnAnimation();
}

void CControlAnimationBase::SetTurnAnimation()
{
    // Those are turns on its feet.
    if (replaces(MotionSet::When::Flies) || replaces(MotionSet::When::Falls))
        return;
    if (!has(eAnimStandTurnLeft) || !has(eAnimStandTurnRight))
        return;

    float yaw_current, yaw_target;
    m_man->direction().get_heading(yaw_current, yaw_target);
    const float away = angle_difference(yaw_target, yaw_current);
    const bool turn_left = !from_right(yaw_target, yaw_current);

    if (IsStandCurAnim() && GetState(cur_anim_info().get_motion()) == PS_STAND)
    {
        // The feet are not moved for a trifle, and a turn is brought to its end.
        const bool turning = prev_motion == eAnimStandTurnLeft || prev_motion == eAnimStandTurnRight;
        if (away > deg2rad(turning ? g_turns->ends_at : g_turns->begins_at))
            m_object->SetTurnAnimation(turn_left);
        if (!goes_its_way())
        {
            m_turns_first = false;
            m_turns_for = 0.f;
        }
        return;
    }

    if (turns_first(away))
    {
        m_object->SetTurnAnimation(turn_left);
        m_asked = cur_anim_info().get_motion();
    }
}

bool CControlAnimationBase::goes_its_way() const
{
    return m_man->path_builder().is_moving_on_path() && m_object->path().enabled();
}

// The speed the way is meant for where the body is. Where the way would have it stand and turn it turns as it goes, and
// who stands turns first by himself (turns_first).
u32 CControlAnimationBase::way_gait() const
{
    const CDetailPathManager& line = m_man->path_builder().detail();
    const auto& path = line.path();
    const u32 point = line.curr_travel_point_index();
    if (point >= path.size())
        return MonsterMovement::eVelocityParameterStand;
    const u32 here = path[point].velocity;
    return here == MonsterMovement::eVelocityParameterStand && point + 1 < path.size() ? path[point + 1].velocity : here;
}

// Who stands with his back to his way turns before he goes, but not for ever: something may keep him from it.
bool CControlAnimationBase::turns_first(const float away)
{
    const float speed = m_body.velocity.magnitude();
    if (!goes_its_way() || m_object->drive().yaw() || away < deg2rad(g_turns->goes_at_once) ||
        speed > g_turns->going)
    {
        m_turns_first = false;
        m_turns_for = 0.f;
        return false;
    }
    if (m_turns_for <= 0.f)
        m_turns_first = away > deg2rad(g_turns->turns_first) && speed < g_turns->standing;
    if (m_turns_first)
    {
        m_turns_for += m_object->client_update_fdelta();
        m_turns_first = m_turns_for < g_turns->turns_longest;
    }
    return m_turns_first;
}

// How far it has yet to turn to where it goes.
float CControlAnimationBase::turn_to_go() const
{
    if (!goes_its_way() || has_override_animation() || m_object->drive().yaw() || replaces(MotionSet::When::Flies) ||
        replaces(MotionSet::When::Falls))
        return 0.f;
    float yaw_current, yaw_target;
    m_man->direction().get_heading(yaw_current, yaw_target);
    return angle_difference(yaw_target, yaw_current);
}

//////////////////////////////////////////////////////////////////////////
// SelectVelocities
// In:	path, target_yaw, анимация
// Out:	установить linear и angular velocities,
//		по скорости движения выбрать финальную анимацию из Velocity_Chain
void CControlAnimationBase::SelectVelocities()
{
    const float kept = beast::kept_in_turn(turn_to_go());
    m_cur_anim.speed._set_target(-1.f);

    if (m_object->state_invisible)
    {
        // если невидимый, то установить скорость из пути
        m_held = 0.f;
        m_held_back = false;
        SMotionVel path_vel{};
        if (m_man->path_builder().is_moving_on_path())
        {
            const CDetailPathManager::STravelParams& params = m_object->movement().detail().velocity(way_gait());
            path_vel.set(_abs(params.linear_velocity), params.real_angular_velocity);
        }
        m_object->move().set_velocity(path_vel.linear * kept);
        m_object->dir().set_heading_speed(path_vel.angular);
        m_object->dir().set_full_speed(0.f);
        return;
    }

    const float linear = _abs(m_anim_storage[m_asked]->velocity.velocity.linear), goal = linear * kept;
    if (fis_zero(linear))
        stop_now();
    else if (accel_check_braking(g_held->stops_short, linear)) // - проверить на возможность торможения
        m_object->move().stop_accel();
    else
    {
        CControlMovementBase& move = m_object->move();
        move.set_velocity(goal);
        // Before a sharp turn it slows down as hard as it can.
        if (kept < 1.f && m_man->movement().velocity_current() > move.velocity())
            move.set_accel(_max(move.accel(), beast::going->hard_braking));
    }

    // Nobody runs on the spot: who is held stands until he gets on, and begins from a stand when he has nowhere to go yet.
    const Held& held_by = *g_held;
    const gait::Gait* const asked = fis_zero(linear) ? nullptr : gait_of(first_motion(m_asked));
    const bool held = asked && asked->goes() && !has_override_animation() &&
        m_body.velocity.magnitude() < (m_held_back ? _min(held_by.moves, goal * held_by.moves_share) :
                                                        _min(held_by.still, goal * held_by.still_share));
    m_held = held ? m_held + m_object->client_update_fdelta() : 0.f;
    m_held_back = m_held > held_by.patience;
    if (m_held_back && !goes_its_way())
        m_object->move().stop();

    if (!fis_zero(linear) && cur_anim_info().get_motion() == m_asked)
    {
        const float speed = m_man->movement().real_velocity();
        float soon = speed;
        def_lerp(soon, m_object->move().velocity(), m_object->move().accel(), g_changes->seen_in);

        EMotionAnim fit{};
        float rate{};
        if (gait_of_pair(speed, soon, m_asked, fit, rate))
        {
            cur_anim_info().set_motion(fit);
            m_cur_anim.speed._set_target(rate);
        }
    }

    // установка угловой скорости
    const EMotionAnim motion = cur_anim_info().get_motion();
    const bool on_spot = motion == eAnimStandTurnLeft || motion == eAnimStandTurnRight;
    const bool scripted = m_object->GetScriptControl();
    float turn = m_anim_storage[motion]->velocity.velocity.angular_real;
    if (m_tAction == ACT_ATTACK)
        turn *= m_object->m_melee_rotation_factor; // todo: make as an external factor
    if (on_spot && !scripted)
        turn = turn_by_clip(turn);
    m_object->dir().set_heading_speed(turn);
    m_object->dir().set_full_speed(on_spot || scripted || !goes_its_way() ? 0.f : linear);
}

void CControlAnimationBase::CheckVelocityBounce()
{
    Fvector temp_vec;
    m_object->character_physics_support()->movement()->GetCharacterVelocity(temp_vec);
    float prev_speed = m_prev_character_velocity;
    float cur_speed = temp_vec.magnitude();

    // prepare
    if (fis_zero(prev_speed))
        prev_speed = 0.01f;
    if (fis_zero(cur_speed))
        cur_speed = 0.01f;

    float ratio = ((prev_speed > cur_speed) ? (prev_speed / cur_speed) : (cur_speed / prev_speed));

    if (ratio > g_bounce->speed_bounce)
    {
        if (prev_speed > cur_speed)
            ratio = -ratio;

        // prepare event
        SEventVelocityBounce event(ratio);
        m_man->notify(ControlCom::eventVelocityBounce, &event);
    }
    m_prev_character_velocity = cur_speed;
}

void CControlAnimationBase::ScheduledInit()
{
    spec_params = 0;
    accel_deactivate();
}
