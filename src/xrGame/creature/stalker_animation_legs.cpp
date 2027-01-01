////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_animation_legs.cpp
//	Created 	: 25.02.2003
//  Modified 	: 19.11.2004
//	Author		: Dmitriy Iassenev
//	Description : Stalker animation manager : legs animations
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "creature/stalker_animation_manager.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "creature/sight_manager.h"
#include "creature/stalker_movement_manager_smart_cover.h"
#include "creature/stalker_animation_data.h"
#include "creature/ai/ai_monsters_anims.h"
#include "base/ai_monster_space.h"
#include "creature/CustomMonster.h"
#include "creature/movement_manager.h"
#include "creature/stalker_animation_pair.h"
#include "creature/stalker_animation_state.h"
#include "creature/stalker_movement_manager_base.h"

#include "creature/stalker_animation_manager_impl.h"

#include "Include/xrRender/KinematicsAnimated.h"
#include "Include/xrRender/animation_blend.h"
#include "xrCore/Animation/Gait.h"
#include "xrCore/Animation/Springs.h"
#include "xrCore/MotionFlags.h"
#include "xrCore/Tuning.h"

#include <cmath>

namespace
{
// The clips of who is hurt, among the states of the data storage.
constexpr u32 hurt_state = 2;

// configs\engine\stalker_gait.ltx; angles in radians
struct LegsData
{
    float gait_fades_for, stand_fades_for, match_fades_for; // seconds
    u32 direction_lasts;                                    // ms
    float limps_under, limps_until;
    float asks_from_speed, asks_from_turn;
    float lands_at;
    footwork::TurnPace danger_turn, calm_turn;
    Fvector2 calm_turn_by_clip;
    float beyond_spine;

    void Read(const Tuning::Section& in)
    {
        in(gait_fades_for, "gait_fades_for");
        in(stand_fades_for, "stand_fades_for");
        in(match_fades_for, "match_fades_for");
        in(direction_lasts, "direction_lasts");
        in(limps_under, "limps_under");
        in(limps_until, "limps_until");
        in(asks_from_speed, "asks_from_speed");
        in(asks_from_turn, "asks_from_turn");
        in(lands_at, "lands_at");
        in(danger_turn.most, "danger_turn_most");
        in(danger_turn.pull, "danger_turn_pull");
        in(calm_turn.most, "calm_turn_most");
        in(calm_turn.pull, "calm_turn_pull");
        in(calm_turn_by_clip, "calm_turn_by_clip", 0.f, type_max<float>);
        in(beyond_spine, "beyond_spine");
        for (float* const angle : {&asks_from_turn, &danger_turn.most, &calm_turn.most, &beyond_spine})
            *angle = deg2rad(*angle);
    }
};
const Tuning::Table<LegsData> g_legs{"engine_stalker_legs"};
} // namespace

void CStalkerAnimationManager::legs_play_callback(CBlend* blend)
{
    CAI_Stalker* object = (CAI_Stalker*)blend->CallbackParam;
    VERIFY(object);

    CStalkerAnimationPair& pair = object->animation().legs();
    pair.on_animation_end();
}

bool CStalkerAnimationManager::need_look_back() const
{
    if (m_looking_back)
        return (true);

    if (m_previous_speed_direction != eMovementDirectionBackward)
        return (false);

    if (m_change_direction_time > Device.dwTimeGlobal)
        return (false);

    m_looking_back = ::Random.randI(2) + 1;
    return (true);
}

// How the body is turned against its way, for the aim to stay within what the spine bends.
void CStalkerAnimationManager::choose_direction(const float yaw)
{
    stalker_movement_manager_smart_cover& movement = object().movement();
    const float offset = angle_normalize_signed(yaw - movement.head_orientation().current.yaw);
    const EMovementDirection direction = footwork::direction_by(offset, m_current_direction);
    if (direction != m_current_direction &&
        (Device.dwTimeGlobal - m_direction_since >= g_legs->direction_lasts ||
            footwork::is_across(offset, m_current_direction)))
    {
        m_current_direction = direction;
        m_direction_since = Device.dwTimeGlobal;
    }
    movement.m_body.target.yaw = angle_normalize_signed(yaw + footwork::body_turn(m_current_direction));
}

// Which way it goes as it is turned now.
void CStalkerAnimationManager::choose_speed_direction(const float yaw)
{
    const float offset = angle_normalize_signed(yaw - object().movement().body_orientation().current.yaw);
    const EMovementDirection direction = footwork::direction_by(offset, m_previous_speed_direction);
    if (direction == m_previous_speed_direction)
        return;

    if (m_change_direction_time < Device.dwTimeGlobal)
        m_change_direction_time = Device.dwTimeGlobal;
    m_previous_speed_direction = direction;
}

void CStalkerAnimationManager::feel_wounds()
{
    m_limps = object().GetfHealth() < (m_limps ? g_legs->limps_until : g_legs->limps_under);
}

MotionID CStalkerAnimationManager::hurt_animation() const
{
    const stalker_movement_manager_smart_cover& movement = object().movement();
    if (!m_limps || movement.mental_state() != eMentalStateFree || weapon_at_shoulder())
        return {};

    // The name of the calm one is the second: a set may have none.
    const xr_vector<MotionID>& clips = m_data_storage->m_part_animations.A[hurt_state]
                                           .m_movement.A[movement.gait_type()]
                                           .A[eMovementDirectionForward]
                                           .A;
    return clips.size() > 1 ? clips[1] : MotionID();
}

MotionID CStalkerAnimationManager::legs_move_animation()
{
    m_no_move_actual = false;
    m_turn = footwork::Side::None;

    stalker_movement_manager_smart_cover& movement = object().movement();

    VERIFY((movement.body_state() == eBodyStateStand) || (movement.mental_state() != eMentalStateFree));

    const auto& clips = m_data_storage->m_part_animations.A[body_state()].m_movement.A[movement.gait_type()].A;
    if (eMentalStateDanger != movement.mental_state())
    {
        m_target_speed = movement.speed(eMovementDirectionForward);
        m_last_non_zero_speed = m_target_speed;

        m_torso_steps = clips[eMovementDirectionForward].A[1];
        const MotionID hurt = hurt_animation();
        return hurt.valid() ? hurt : m_torso_steps;
    }

    // Who is told to stand makes his last steps the way he went.
    if (movement.movement_type() != eMovementTypeStand)
    {
        float yaw, pitch;
        object().sight().GetDirectionAngles(yaw, pitch);
        yaw = angle_normalize_signed(-yaw);
        choose_direction(yaw);
        choose_speed_direction(yaw);
    }

    m_target_speed = movement.speed(m_previous_speed_direction);
    m_last_non_zero_speed = m_target_speed;

    return m_torso_steps = clips[m_previous_speed_direction].A[0];
}

MotionID CStalkerAnimationManager::legs_no_move_animation()
{
    m_target_speed = 0.f;
    m_stood_at = Device.dwFrame;

    if (!m_no_move_actual)
    {
        m_no_move_actual = true;
        if (m_crouch_state_config == -1)
            m_crouch_state = ::Random.randI(2);
        else
            m_crouch_state = m_crouch_state_config;
    }

    m_change_direction_time = Device.dwTimeGlobal;

    const EBodyState body_state = this->body_state();
    const xr_vector<MotionID>& animation = m_data_storage->m_part_animations.A[body_state].m_in_place->A;
    const bool calm = object().movement().mental_state() == eMentalStateFree;

    m_turn = footwork::side_of_turn(left_to_turn(), m_turn);
    switch (m_turn)
    {
    case footwork::Side::Right: return animation[calm ? 4 : 2];
    case footwork::Side::Left: return animation[calm ? 5 : 3];
    default: break;
    }

    if (calm)
        return animation[1];
    if (body_state == eBodyStateCrouch)
        return animation[m_crouch_state];
    return animation[0];
}

MotionID CStalkerAnimationManager::assign_legs_animation()
{
    if (standing())
        return m_torso_steps = legs_no_move_animation();

    return legs_move_animation();
}

bool CStalkerAnimationManager::stands() const { return m_stood_at == Device.dwFrame; }

// To the right, and never so that the spine would have to go the long way round.
float CStalkerAnimationManager::left_to_turn() const
{
    const stalker_movement_manager_smart_cover& movement = object().movement();
    const SBoneRotation& body = movement.body_orientation();
    const float looks = movement.head_orientation().current.yaw;
    float target = body.target.yaw;
    object().sight().vfValidateAngleDependency(body.current.yaw, target, looks);
    const float left = angle_normalize_signed(target - body.current.yaw);
    const bool same_side = angle_normalize_signed(looks - body.current.yaw) * float(m_turn) >= 0.f;
    return same_side ? footwork::keep_side(left, m_turn) : left;
}

void CStalkerAnimationManager::learn_gaits()
{
    if (m_gaits_known || !m_skeleton_animated || !m_skeleton_animated->LL_Legs())
        return;
    m_gaits_known = true;

    const auto ask = [this](const xr_vector<MotionID>& motions) {
        for (const MotionID motion : motions)
            if (motion.valid())
                m_skeleton_animated->LL_Gait(motion);
    };
    for (const CStalkerAnimationState& state : m_data_storage->m_part_animations.A)
    {
        for (const auto& type : state.m_movement.A)
            for (const CAniVector& direction : type.A)
                ask(direction.A);
        if (state.m_in_place)
            ask(state.m_in_place->A);
    }
}

void CStalkerAnimationManager::remember_foot()
{
    const BlendRef& shown = legs().blend();
    const gait::Gait* const clip = shown ? m_skeleton_animated->LL_Gait(shown->motionID) : nullptr;
    if (!clip)
        return;
    if (const std::optional<u32> foot = footwork::last_foot(*clip, shown->timeCurrent))
        m_stands_on = foot;
}

float CStalkerAnimationManager::nearest_moment(const MotionID motion, const footwork::Span& span) const
{
    const u16 part = m_skeleton_animated->LL_GetMotionDef(motion)->bone_or_part;
    BoneSet counted;
    if (const gait::Legs* const known = m_skeleton_animated->LL_Legs())
    {
        for (const gait::Leg& leg : known->legs)
            for (const u16 bone : {leg.thigh, leg.calf, leg.foot, leg.toe})
                counted.set(bone);
    }
    else if (part < MAX_PARTS)
    {
        for (const u32 bone : m_skeleton_animated->partitions().part(part).bones)
            counted.set(bone);
    }
    return m_skeleton_animated->LL_NearestMoment(motion, part, counted, span.from, span.to);
}

// A gait goes on in the step the one before it is in. From a stand it begins on the foot that is free, and after anything else
// in the pose nearest to what is shown.
CycleStart CStalkerAnimationManager::legs_start(const MotionID motion)
{
    remember_foot();
    const gait::Gait* const next = m_skeleton_animated->LL_Gait(motion);
    if (stands())
        return {.within = next && next->known() ? g_legs->stand_fades_for : -1.f};

    if (!next || !next->goes())
        return {.seconds = nearest_moment(motion, {0.f, float(m_skeleton_animated->LL_MotionFrames(motion)) * SAMPLE_SPF})};

    const BlendRef& shown = legs().blend();
    const gait::Gait* const now = shown ? m_skeleton_animated->LL_Gait(shown->motionID) : nullptr;
    if (now && now->goes())
    {
        const float phase = now->phase_at(shown->timeCurrent);
        if (phase >= 0.f && next->kind == gait::Kind::Loop && next->phase_at(0.f) >= 0.f)
            return {.seconds = next->moment_of(phase), .within = g_legs->gait_fades_for};
    }
    else if (m_stands_on)
    {
        if (const std::optional<footwork::Span> span = footwork::first_step(*next, *m_stands_on))
            return {.seconds = nearest_moment(motion, *span), .within = g_legs->gait_fades_for};
    }
    return {.seconds = nearest_moment(motion, {0.f, next->seconds}), .within = g_legs->gait_fades_for};
}

StalkerMatcher::Set CStalkerAnimationManager::wanted_set() const
{
    const stalker_movement_manager_smart_cover& movement = object().movement();
    if (stands() || movement.movement_type() == eMovementTypeStand || movement.way_ahead().count < 2 ||
        movement.current_params().cover() || object().body_carried())
        return StalkerMatcher::Set::None;

    if (movement.mental_state() == eMentalStateFree && movement.movement_type() == eMovementTypeWalk && !m_limps &&
        body_state() == eBodyStateStand && !weapon_at_shoulder())
        return StalkerMatcher::Set::CalmWalk;

    if (movement.mental_state() == eMentalStateDanger && movement.movement_type() == eMovementTypeRun &&
        body_state() == eBodyStateCrouch && m_previous_speed_direction == eMovementDirectionForward)
        return StalkerMatcher::Set::CrouchedRun;

    return StalkerMatcher::Set::None;
}

void CStalkerAnimationManager::ask_match(const StalkerMatcher::Set set)
{
    const stalker_movement_manager_smart_cover& movement = object().movement();
    const way::Ahead& ahead = movement.way_ahead();
    const way::State& state = movement.way_state();
    const Fvector direction = way::direction_at(ahead, state.along);
    const float wanted_heading = movement.m_body.target.yaw;
    if (_abs(m_target_speed - m_asked_speed) > g_legs->asks_from_speed ||
        direction.dotproduct(m_asked_way) < _cos(g_legs->asks_from_turn) ||
        angle_difference(wanted_heading, m_asked_heading) > g_legs->asks_from_turn)
    {
        ++m_question;
        m_asked_speed = m_target_speed;
        m_asked_way = direction;
        m_asked_heading = wanted_heading;
    }

    StalkerMatcher::Request request;
    request.set = set;
    request.place = object().Position();
    request.heading = movement.m_body.current.yaw;
    request.wanted_heading = wanted_heading;
    request.turns = movement.m_body.speed;
    request.velocity.mul(direction, state.speed);
    request.ahead = ahead;
    request.state = state;
    request.pull = movement.way_pull();
    request.serial = m_question;
    m_matcher.ask(request);
}

void CStalkerAnimationManager::take_match(const StalkerMatcher::Choice& choice)
{
    if (m_asks == StalkerMatcher::Set::None || !choice.motion.valid() || !m_torso_steps.valid() || !object().g_Alive())
        return;
    // A clip of the whole body is played on the legs alone: the torso keeps its own.
    const u16 part = m_skeleton_animated->LL_GetMotionDef(m_torso_steps)->bone_or_part;
    if (part == BI_NONE)
        return;

    remember_foot();
    legs().animation(choice.motion);
    legs().make_inactual();
    legs().play(m_skeleton_animated, legs_play_callback, part,
        {.seconds = choice.starts, .within = g_legs->match_fades_for, .in_place = choice.in_place});
    m_matched = m_asks;
}

void CStalkerAnimationManager::leave_legs()
{
    legs().reset();
    m_matcher.rest();
    m_asks = m_matched = StalkerMatcher::Set::None;
    m_stands_on.reset();
    m_turn = footwork::Side::None;
    m_turn_speed = 0.f;
    m_follows_aim = false;
}

void CStalkerAnimationManager::play_legs()
{
    learn_gaits();
    feel_wounds();
    const MotionID animation = assign_legs_animation();
    const stalker_movement_manager_smart_cover& movement = object().movement();

    const StalkerMatcher::Set asked = std::exchange(m_asks, wanted_set());
    if (m_asks != StalkerMatcher::Set::None && m_matcher.has(m_asks))
        ask_match(m_asks);
    else
    {
        m_asks = StalkerMatcher::Set::None;
        m_matcher.rest();
    }

    // The last steps before a stand are made in the clip he went by. A clip that was found stays until another one is, and
    // where the search begins it has this frame to find the first one.
    const bool runs_out = !stands() && movement.movement_type() == eMovementTypeStand;
    const bool searched = m_asks != StalkerMatcher::Set::None && (m_asks == m_matched || m_asks != asked);
    if (animation.valid() && !(legs().blend() && (runs_out || searched)))
    {
        m_matched = StalkerMatcher::Set::None;
        legs().animation(animation);
        if (!legs().actual())
            legs().play(m_skeleton_animated, legs_play_callback, BI_NONE, legs_start(animation));
    }

    if (!legs().blend())
        return;
    if (!fis_zero(m_target_speed))
        object().movement().setup_speed_from_animation(m_target_speed);
    keep_pace(object().client_update_fdelta());
}

void CStalkerAnimationManager::keep_pace(const float seconds)
{
    const BlendRef& blend = legs().blend();
    const gait::Gait* const clip = m_skeleton_animated->LL_Gait(blend->motionID);
    if (!clip || !clip->goes() || stands())
        return;

    const stalker_movement_manager_smart_cover& movement = object().movement();
    const float authored = m_skeleton_animated->LL_GetMotionDef(blend->motionID)->Speed();
    // The last steps are timed for a foot to come down where he stops.
    const std::optional<float> stops_in = movement.seconds_to_stop();
    if (stops_in && blend->playing && !blend->stop_at_end && blend->speed > 0.f && authored > 0.f)
    {
        const float rate =
            footwork::rate_to_land(*clip, blend->timeCurrent, *stops_in * authored, blend->speed / authored);
        blend->speed += (rate * authored - blend->speed) * springs::share(g_legs->lands_at, seconds);
        return;
    }
    gait::keep_pace(*blend, *clip, authored, movement.speed(object().character_physics_support()->movement()), seconds);
}

// The arms go with the legs where both clips were made for it: one that was found is another clip, in the same step.
void CStalkerAnimationManager::lead_torso()
{
    const BlendRef &chest = torso().blend(), &steps = legs().blend();
    if (!chest || !steps || !m_torso_steps.valid())
        return;
    const auto goes_with_others = [this](const MotionID motion) {
        return !!(m_skeleton_animated->LL_GetMotionDef(motion)->flags & esmSyncPart);
    };
    if (!goes_with_others(chest->motionID) || !goes_with_others(m_torso_steps))
        return;

    if (steps->motionID == m_torso_steps)
    {
        chest->timeCurrent = steps->timeCurrent;
        chest->speed = steps->speed;
        return;
    }
    const gait::Gait* const shown = m_skeleton_animated->LL_Gait(steps->motionID);
    const gait::Gait* const own = m_skeleton_animated->LL_Gait(m_torso_steps);
    if (!shown || !own || own->phase_at(0.f) < 0.f)
        return;
    if (const float phase = shown->phase_at(steps->timeCurrent); phase >= 0.f)
        chest->timeCurrent = own->moment_of(phase);
}

// In danger the body turns at once when the aim goes further than the spine bends, and does not stop before it is there.
void CStalkerAnimationManager::follow_aim()
{
    SBoneRotation& body = object().movement().m_body;
    const float aim = object().movement().m_head.target.yaw;
    const float off = angle_difference(body.current.yaw, aim);
    m_follows_aim = off > (m_follows_aim ? EPS_L : g_legs->beyond_spine);
    if (m_follows_aim)
        body.target.yaw = aim;
}

std::optional<float> CStalkerAnimationManager::turn_on_the_spot(const float seconds)
{
    CSightManager& sight = object().sight();
    if (!stands() || seconds <= 0.f || object().body_carried() || sight.current_action().change_body_speed())
    {
        m_turn_speed = 0.f;
        m_follows_aim = false;
        return {};
    }

    const bool calm = object().movement().mental_state() == eMentalStateFree;
    if (calm || !sight.enabled())
        m_follows_aim = false;
    else
        follow_aim();

    const float left = left_to_turn();
    if (_abs(left) < EPS_L)
    {
        m_turn_speed = 0.f;
        return {};
    }

    SBoneRotation& body = object().movement().m_body;
    footwork::TurnPace pace = calm ? g_legs->calm_turn : g_legs->danger_turn;
    if (calm)
        pace.most = _min(body.speed, pace.most);
    const BlendRef& blend = legs().blend();
    const gait::Gait* const clip =
        blend && m_turn != footwork::Side::None ? m_skeleton_animated->LL_Gait(blend->motionID) : nullptr;
    if (clip && clip->kind == gait::Kind::Turn && !fis_zero(clip->spin))
    {
        const float authored = m_skeleton_animated->LL_GetMotionDef(blend->motionID)->Speed();
        const float turns = footwork::turn_of_clip(*clip, blend->timeCurrent) * authored;
        if (calm)
            pace.most = clampr(turns, g_legs->calm_turn_by_clip.x, g_legs->calm_turn_by_clip.y);
        else if (turns > EPS_L)
            blend->speed = authored * clampr(_abs(m_turn_speed) / turns, gait::g_pace->least_rate, gait::g_pace->most_rate);
    }

    const float speed = footwork::turn_speed(m_turn_speed * left > 0.f ? _abs(m_turn_speed) : 0.f, left, pace, seconds);
    const float turned = _min(speed * seconds, _abs(left));
    m_turn_speed = turned < _abs(left) ? std::copysign(speed, left) : 0.f;

    // The sight finds nothing left to turn it by.
    const float target = body.target.yaw;
    body.current.yaw = body.target.yaw = angle_normalize_signed(body.current.yaw + std::copysign(turned, left));
    return target;
}
