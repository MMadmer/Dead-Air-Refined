// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How the motions of a creature go with its body: a gait goes round and into another one by the step, at the pace of the
// ground under it; a turn goes by the feet of its clip; an attack begins where it reaches; the body bends as it goes.
#include "StdAfx.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/ai_monster_utils.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/beast_gait.h"
#include "creature/ai/monsters/control_animation.h"
#include "creature/ai/monsters/control_direction.h"
#include "creature/ai/monsters/control_direction_base.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/control_path_builder.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/CustomMonster.h"
#include "creature/detail_path_manager.h"
#include "creature/movement_manager.h"
#include "Common/world/BodyFrame.h"
#include "Include/xrRender/Kinematics.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "Include/xrRender/RenderVisual.h"
#include "Include/xrRender/animation_blend.h"
#include "object/creature_drive.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "xrCore/Animation/Springs.h"
#include "xrCore/Tuning.h"
#include "xrNav/Path.h"

#include <algorithm>
#include <cmath>

namespace
{
// configs\engine\beast_gait.ltx
struct Measures
{
    float quick, carried;

    void Read(const Tuning::Section& in)
    {
        in(quick, "quick");
        in(carried, "carried");
    }
};
const Tuning::Table<Measures> g_measures{"engine_beast_body"};

struct Joins
{
    u32 round_keys;
    float round_gap, round_trifle;
    float within_step, within_stand;
    float searched;
    float told_from;

    void Read(const Tuning::Section& in)
    {
        in(round_keys, "round_keys", 2);
        in(round_gap, "round_gap");
        in(round_trifle, "round_trifle");
        in(within_step, "within_step");
        in(within_stand, "within_stand");
        in(searched, "searched");
        in(told_from, "told_from");
    }
};
const Tuning::Table<Joins> g_joins{"engine_beast_motion"};

struct ClipTurns
{
    float run_turns, run_comes, run_goes;
    float spot_turns;
    float haste;

    void Read(const Tuning::Section& in)
    {
        in(run_turns, "run_clip_turns");
        in(run_comes, "run_clip_comes");
        in(run_goes, "run_clip_goes");
        in(spot_turns, "spot_clip_turns", EPS);
        in(haste, "haste", 1.f);
    }
};
const Tuning::Table<ClipTurns> g_clip_turns{"engine_beast_turn"};

struct Looks
{
    float way_nearest, way_sooner, way_hint;
    float farthest, chest;

    void Read(const Tuning::Section& in)
    {
        in(way_nearest, "way_nearest");
        in(way_sooner, "way_sooner");
        in(way_hint, "way_hint");
        in(farthest, "farthest");
        in(chest, "chest");
    }
};
const Tuning::Table<Looks> g_looks{"engine_beast_look"};

struct Aims
{
    float widest, straight; // degrees
    float turning, patience;

    void Read(const Tuning::Section& in)
    {
        in(widest, "widest");
        in(straight, "straight");
        in(turning, "turning");
        in(patience, "patience");
    }
};
const Tuning::Table<Aims> g_aims{"engine_beast_aim"};

bool turns_on_spot(const EMotionAnim place) { return place == eAnimStandTurnLeft || place == eAnimStandTurnRight; }

u16 part_of(IKinematicsAnimated& model, const CMotionDef& motion)
{
    return motion.bone_or_part == u16(-1) ? model.LL_PartID("default") : motion.bone_or_part;
}
} // namespace

void CControlAnimationBase::take_model()
{
    m_visual = m_object->Visual();
    m_model = smart_cast<IKinematicsAnimated*>(m_visual);
    m_gaits_asked = false;
    m_rounds.clear();
    m_round = {};

    for (SAnimItem* const item : m_anim_storage)
    {
        if (!item)
            continue;
        item->motions.clear();
        if (!m_model)
            continue;
        for (u32 index = 0;; ++index)
        {
            string128 name;
            xr_sprintf(name, "%s%u", item->target_name.c_str(), index);
            const MotionID motion = m_model->ID_Cycle_Safe(name);
            if (!motion.valid())
                break;
            item->motions.push_back(motion);
        }
    }

    const EMotionAnim stance = has(eAnimWalkFwd) ? eAnimWalkFwd : eAnimStandIdle;
    m_bend.take(m_model, m_object->get_head_bone_name(), first_motion(stance));
}

void CControlAnimationBase::measure_body(const float seconds)
{
    // The legs of a model are told after it is taken. The feet of its motions are measured before they are needed.
    if (!m_gaits_asked && m_model && m_model->LL_Legs())
    {
        m_gaits_asked = true;
        for (u32 place = 0; place < eAnimCount; ++place)
        {
            const SAnimItem* const item = m_anim_storage[place];
            if (!item || (fis_zero(item->velocity.velocity.linear) && !turns_on_spot(EMotionAnim(place))))
                continue;
            for (const MotionID motion : item->motions)
                m_model->LL_Gait(motion);
        }
    }
    if (seconds <= 0.f)
        return;

    const BodyFrame frame = m_object->drive().frame();
    float yaw, target;
    m_man->direction().get_heading(yaw, target);

    const Fvector place = m_object->Position();
    const Fvector way = Fvector().sub(place, m_body.place).mul(1.f / seconds).sub(frame.support_velocity);
    const float spin = (angle_normalize_signed(yaw - m_body.yaw) + m_object->drive().turned(seconds)) / seconds;
    if (m_body.known && way.square_magnitude() < _sqr(g_measures->carried))
    {
        // A step of the physics is not a step of the body.
        const float share = springs::share(g_measures->quick, seconds);
        m_body.velocity.lerp(Fvector(m_body.velocity), way, share);
        m_body.spin += (spin - m_body.spin) * share;
    }
    else
    {
        m_body.velocity.set(0.f, 0.f, 0.f);
        m_body.spin = 0.f;
    }
    m_body.place = place;
    m_body.yaw = yaw;
    m_body.known = true;
    m_body.on_ground = frame.support == SupportKind::Ground;
}

MotionID CControlAnimationBase::first_motion(const EMotionAnim place) const
{
    if (!has(place))
        return {};
    const SAnimItem& item = *m_anim_storage[place];
    const size_t index = item.spec_id > 0 ? size_t(item.spec_id) : 0;
    return index < item.motions.size() ? item.motions[index] : MotionID();
}

// What the feet of a motion say of it. Null: nothing is known of it, or not yet.
const gait::Gait* CControlAnimationBase::gait_of(const MotionID motion) const
{
    if (!m_model || !motion.valid())
        return nullptr;
    const gait::Gait* const measured = m_model->LL_Gait(motion);
    return measured && measured->known() ? measured : nullptr;
}

// Whether a blow of the table is struck in it.
bool CControlAnimationBase::strikes(const MotionID motion) const
{
    return std::ranges::contains(m_attack_anims, motion, &SAAParam::motion);
}

// The gait of a motion that goes round. Most of the gaits of the beasts stop at their end by their files and end about
// where they begin, as one key follows another: they were begun anew at every step, and none ever came in whole. Null: it
// ends elsewhere, or nothing is known of it yet.
const gait::Gait* CControlAnimationBase::round_of(const MotionID motion)
{
    for (const Round& known : m_rounds)
    {
        if (known.motion == motion)
            return known.goes ? &known.loop : nullptr;
    }

    const gait::Gait* const measured = gait_of(motion);
    CMotionDef* const def = measured ? m_model->LL_GetMotionDef(motion) : nullptr;
    if (!def)
        return nullptr;
    if (!def->StopAtEnd())
        return measured;

    Round& made = m_rounds.emplace_back();
    made.motion = motion;
    const u32 keys = m_model->LL_MotionFrames(motion);
    const bool one_way = measured->kind == gait::Kind::Loop || measured->kind == gait::Kind::Other;
    if (keys < g_joins->round_keys || measured->travels || (!one_way && measured->kind != gait::Kind::Turn))
        return nullptr;

    const size_t bones = m_model->dcast_PKinematics()->LL_BoneCount();
    const float last = float(keys - 1) * SAMPLE_SPF - EPS_L;
    xr_vector<Fmatrix> begins(bones), ends(bones), before(bones);
    m_model->LL_MotionPose(motion, 0.f, begins);
    m_model->LL_MotionPose(motion, last, ends);
    m_model->LL_MotionPose(motion, last - SAMPLE_SPF, before);
    float gap = 0.f, step = 0.f;
    for (size_t bone = 0; bone < bones; ++bone)
    {
        gap = _max(gap, begins[bone].c.distance_to(ends[bone].c));
        step = _max(step, before[bone].c.distance_to(ends[bone].c));
    }
    if (gap > g_joins->round_gap * step + g_joins->round_trifle)
        return nullptr;

    made.goes = true;
    made.loop = *measured;
    made.loop.loops = true;
    if (one_way)
        made.loop.kind = gait::Kind::Loop;
    return &made.loop;
}

// Where a motion takes over from the one that is shown. A gait takes the step where the other leaves it, and from anything
// else it begins with the legs the nearest to where they are; what does not go begins with its first key. Nothing: it is
// played as it always was.
std::optional<CycleStart> CControlAnimationBase::start_of(const BlendRef& shown, const MotionID next)
{
    const gait::Gait* const coming = gait_of(next);
    if (!coming)
        return {};
    if (!coming->goes() || IsStandCurAnim() || strikes(next))
        return CycleStart{};
    const gait::Gait* const loop = round_of(next);
    if (!loop)
        return {};

    if (const CBlend* const plays = shown.get(); plays && plays->timeTotal > 0.f)
    {
        const gait::Gait* left = round_of(plays->motionID);
        if (!left)
            left = gait_of(plays->motionID);
        // It is played in the next frame.
        float moment = plays->timeCurrent + plays->speed * m_object->client_update_fdelta();
        if (!plays->stop_at_end && plays->last() > 0.f)
            moment = std::fmod(moment, plays->last());
        const float phase = left && left->goes() ? left->phase_at(moment) : -1.f;
        if (phase >= 0.f && loop->phase_at(0.f) >= 0.f)
            return CycleStart{.seconds = loop->moment_of(phase), .within = g_joins->within_step};
    }

    const gait::Legs* const legs = m_model->LL_Legs();
    if (!legs)
        return {};
    BoneSet counted;
    for (const gait::Leg& leg : legs->legs)
    {
        for (const u16 bone : {leg.thigh, leg.calf, leg.foot, leg.toe})
            counted.set(bone);
    }
    const u16 part = part_of(*m_model, *m_model->LL_GetMotionDef(next));
    const float moment = m_model->LL_NearestMoment(next, part, counted, 0.f, _min(coming->seconds, g_joins->searched));
    return CycleStart{.seconds = moment, .within = g_joins->within_stand};
}

// How fast the feet of the place's motion go over the ground, metres a second. Nothing: they have not told.
float CControlAnimationBase::speed_of_clip(const EMotionAnim place) const
{
    const MotionID motion = first_motion(place);
    const gait::Gait* const measured = gait_of(motion);
    const CMotionDef* const def = measured && measured->goes() ? m_model->LL_GetMotionDef(motion) : nullptr;
    return def ? measured->speed() * def->Speed() : 0.f;
}

// By the feet of its motion, or as the section of the creature says.
beast::Speeds CControlAnimationBase::speeds_of(const EMotionAnim place) const
{
    if (const float clip = speed_of_clip(place); clip > g_joins->told_from)
        return beast::speeds_of(clip);
    const SVelocityParam& told = m_anim_storage[place]->velocity;
    const float speed = _abs(told.velocity.linear);
    return {speed * told.min_factor, speed * told.max_factor};
}

// At a run the clips of turning are played for a turn, by how fast they turn themselves. Where the two of a creature do
// not turn, they show it looking aside, and are left to who looks at its enemy.
void CControlAnimationBase::turn_running()
{
    const EMotionAnim now = cur_anim_info().get_motion();
    if ((now != eAnimRun && now != eAnimRunTurnLeft && now != eAnimRunTurnRight) || !has(eAnimRun) ||
        !has(eAnimRunTurnLeft) || !has(eAnimRunTurnRight))
        return;

    const auto spin_of = [this](const EMotionAnim place) {
        const MotionID motion = first_motion(place);
        const gait::Gait* const measured = gait_of(motion);
        const CMotionDef* const def = measured && measured->goes() ? m_model->LL_GetMotionDef(motion) : nullptr;
        return def ? measured->spin * def->Speed() : 0.f;
    };
    const float left = spin_of(eAnimRunTurnLeft), right = spin_of(eAnimRunTurnRight);
    if (left * right >= 0.f || _min(_abs(left), _abs(right)) < g_clip_turns->run_turns)
        return;

    m_turns_running = true;
    const bool to_right = m_body.spin > 0.f;
    const EMotionAnim side = to_right ? eAnimRunTurnRight : eAnimRunTurnLeft;
    const float own = _abs(to_right ? right : left);
    const float needed = prev_motion == side ? g_clip_turns->run_goes : g_clip_turns->run_comes;
    const bool turns = _abs(m_body.spin) > own * needed && m_body.velocity.magnitude() >= speeds_of(side).least;
    cur_anim_info().set_motion(turns ? side : eAnimRun);
}

// On the spot the feet turn the body, as fast as their clip does. Who has an enemy does not wait for them so long: they
// step after a body that turns up to twice as fast.
float CControlAnimationBase::turn_by_clip(const float asked) const
{
    const MotionID motion = first_motion(cur_anim_info().get_motion());
    const gait::Gait* const measured = gait_of(motion);
    const CMotionDef* const def =
        measured && measured->kind == gait::Kind::Turn ? m_model->LL_GetMotionDef(motion) : nullptr;
    const float own = def ? _abs(measured->spin) * def->Speed() : 0.f;
    if (own < g_clip_turns->spot_turns)
        return asked;
    const float by_clip = own * clampr(asked / own, gait::g_pace->least_rate, gait::g_pace->most_rate);
    return m_tAction == ACT_ATTACK || m_object->EnemyMan.get_enemy() ?
        clampr(asked, by_clip, g_clip_turns->haste * by_clip) :
        by_clip;
}

// A gait and a turn go round by themselves, at the pace of the body.
void CControlAnimationBase::keep_round(const float seconds)
{
    auto* const ctrl_data = static_cast<SControlAnimationData*>(m_man->data(this, ControlCom::eControlAnimation));
    // The one that is chosen is played in the next frame.
    if (!ctrl_data || !ctrl_data->global.actual)
        return;

    const BlendRef shown = ctrl_data->global.blend;
    CBlend* const blend = shown.get();
    const MotionID motion = ctrl_data->global.get_motion();
    const bool own =
        blend && blend->motionID == motion && !m_state_attack && !has_override_animation() && !strikes(motion);
    const gait::Gait* const measured = own ? gait_of(motion) : nullptr;
    const bool goes = measured && measured->goes() && !IsStandCurAnim();
    const bool turns =
        measured && measured->kind == gait::Kind::Turn && turns_on_spot(cur_anim_info().get_motion());
    if (!goes && !turns)
    {
        ctrl_data->set_speed(m_cur_anim.speed._get_target());
        return;
    }

    CMotionDef* const def = m_model->LL_GetMotionDef(motion);
    const gait::Gait* const loop = round_of(motion);
    if (loop)
    {
        blend->stop_at_end = false;
        // With every turn of a motion that the file ends another of its place may follow, from the same step.
        const bool begins = m_round == shown && blend->timeCurrent < m_round_moment;
        m_round = shown;
        m_round_moment = blend->timeCurrent;
        if (begins && def->StopAtEnd())
        {
            select_animation();
            if (!ctrl_data->global.actual)
                return;
        }
    }

    const float authored = def->Speed(), body = m_body.velocity.magnitude();
    if (turns)
    {
        const float own_spin = _abs(measured->spin) * authored, asked = m_object->dir().heading().speed_target;
        const float rate =
            own_spin > EPS_L ? clampr(asked / own_spin, gait::g_pace->least_rate, gait::g_pace->most_rate) : 1.f;
        ctrl_data->set_speed(authored * rate);
    }
    else if (loop)
    {
        gait::keep_pace(*blend, *loop, authored, body, seconds);
        ctrl_data->set_speed(blend->speed);
    }
    else
        ctrl_data->set_speed(authored * gait::pace(body, measured->speed() * authored).rate);
}

// Where the way leads a little ahead, radians to the right of the body.
float CControlAnimationBase::way_aside() const
{
    if (m_object->drive().finds_own_way() || !goes_its_way() || spec_params & ASP_MOVE_BKWD)
        return 0.f;

    const CDetailPathManager& line = m_man->path_builder().detail();
    const auto& path = line.path();
    const Fvector here = m_object->Position();
    Fvector there = here;
    float rest = g_looks->way_nearest + g_looks->way_sooner * m_body.velocity.magnitude();
    for (size_t point = size_t(line.curr_travel_point_index()) + 1; point < path.size() && rest > 0.f; ++point)
    {
        const float piece = there.distance_to(path[point].position);
        there.lerp(Fvector(there), path[point].position, piece > rest ? rest / piece : 1.f);
        rest -= piece;
    }

    const Fvector way = there.sub(here);
    const float right = way.dotproduct(m_object->XFORM().i), ahead = way.dotproduct(m_object->XFORM().k);
    return std::hypot(right, ahead) > g_looks->way_hint ? std::atan2(right, ahead) : 0.f;
}

void CControlAnimationBase::bend_body(const float seconds)
{
    BodyBend::Wish wish;
    const EMotionAnim place = cur_anim_info().get_motion();
    const auto* const ctrl_data =
        static_cast<const SControlAnimationData*>(m_man->data(this, ControlCom::eControlAnimation));
    const bool own = ctrl_data && !m_state_attack && !has_override_animation() && m_body.on_ground &&
        GetState(place) == PS_STAND && !strikes(ctrl_data->global.get_motion());
    const bool goes = own && !IsStandCurAnim(), turns = own && turns_on_spot(place);
    if (goes)
    {
        wish.lean = beast::lean(m_body.velocity.magnitude(), m_body.spin);
        wish.way = way_aside();
    }
    else if (turns)
    {
        float yaw, target;
        m_man->direction().get_heading(yaw, target);
        wish.way = angle_normalize_signed(target - yaw);
    }

    const bool looks_aside = !m_turns_running && (place == eAnimRunTurnLeft || place == eAnimRunTurnRight);
    const CEntityAlive* const enemy = m_object->EnemyMan.get_enemy();
    if (enemy && !looks_aside && !m_object->GetScriptControl() &&
        (goes || turns || (own && place == eAnimStandIdle)))
    {
        Fvector there = m_object->EnemyMan.known_position();
        if (m_object->EnemyMan.see_enemy_now())
            enemy->Center(there);
        else
            there.y += g_looks->chest;
        const Fmatrix& stands = m_object->XFORM();
        Fvector head;
        stands.transform_tiny(head, m_bend.head());
        const Fvector way = there.sub(head);
        if (way.magnitude() < g_looks->farthest)
            wish.look = Fvector().set(way.dotproduct(stands.i), way.dotproduct(stands.j), way.dotproduct(stands.k));
    }
    if (enemy)
        if (const auto over = m_man->animation().strikes().passes_over(*enemy))
            wish.stoop = {over->ahead, over->height, over->wanted};
    m_bend.update(wish, seconds);
}

// The variants of the attack a strike of which reaches so far aside of where the body looks; the angle is as those of the
// table are. All of them, where the table knows none.
u32 CControlAnimationBase::strikes_at(const float angle) const
{
    const float widest = deg2rad(g_aims->widest), straight = deg2rad(g_aims->straight);
    const xr_vector<MotionID>& variants = m_anim_storage[eAnimAttack]->motions;
    u32 fit = 0;
    bool any = false;
    for (u32 variant = 0; variant < variants.size() && variant < 32; ++variant)
    {
        bool told = false, reaches = false;
        for (const SAAParam& strike : m_attack_anims)
        {
            if (!(strike.motion == variants[variant]))
                continue;
            told = true;
            const auto [least, most] = std::minmax({strike.foh.from_yaw, strike.foh.to_yaw});
            reaches = reaches || (least <= angle && angle <= most);
        }
        any = any || told;
        if ((reaches || !told) && _abs(angle) <= widest)
            fit |= u32(1) << variant;
    }
    return !any || (!fit && _abs(angle) <= straight) ? every_strike : fit;
}

// Whether the enemy is where a strike reaches him. Until he is the body turns to him, and if it cannot turn it strikes all
// the same: it never stands for ever.
bool CControlAnimationBase::may_strike()
{
    const CEntityAlive* const enemy = m_object->EnemyMan.get_enemy();
    if (!enemy || m_object->GetScriptControl() || replaces(MotionSet::When::Flies))
        return true;

    const CreatureDrive& drive = m_object->drive();
    const Fvector there = drive.to_level(Fvector().sub(enemy->Position(), m_object->Position()));
    const float angle = fis_zero(there.x) && fis_zero(there.z) ?
        0.f :
        angle_normalize_signed(there.getH() - drive.to_level(m_object->Direction()).getH());
    m_strikes = strikes_at(angle);
    if (!m_strikes)
    {
        m_strike_waits = _abs(m_body.spin) > g_aims->turning ? 0.f : m_strike_waits + m_object->client_update_fdelta();
        if (m_strike_waits < g_aims->patience)
        {
            m_object->dir().face_target(enemy->Position());
            return false;
        }
        m_strikes = every_strike;
    }
    m_strike_waits = 0.f;
    return true;
}
