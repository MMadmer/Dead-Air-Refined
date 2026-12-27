#include "StdAfx.h"
#include "creature/ai/monsters/control_animation.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/control_manager.h"
#include "alife/ai_trace.h"
#include "object/GameObject.h"
#include "player/step_manager.h"

#include <algorithm>
#include <utility>

void SAnimationPart::set_motion(MotionID const& m)
{
    VERIFY(m.valid());
    motion = m;
    start.reset();
}

void CControlAnimation::reinit()
{
    inherited::reinit();

    m_skeleton_animated = smart_cast<IKinematicsAnimated*>(m_object->Visual());

    m_anim_events.clear();
    m_strikes.drop();

    m_global_animation_end = false;
}

void CControlAnimation::reset_data()
{
    m_data.global.init();
    m_data.set_speed(-1.f);
}

void CControlAnimation::update_frame()
{
    // move to schedule update
    m_skeleton_animated->UpdateTracks();

    // The events of the motion come before its end is told and another one takes its place.
    check_events(m_data.global);

    check_callbacks();

    play();
}

static void global_animation_end_callback(CBlend* B)
{
    CControlAnimation* controller = (CControlAnimation*)B->CallbackParam;
    controller->m_global_animation_end = true;
}

void CControlAnimation::play()
{
    if (!m_data.global.actual)
    {
        play_part(m_data.global, global_animation_end_callback);
        if (m_data.global.blend)
            m_saved_global_speed = m_data.global.blend->speed;
    }

    if (m_data.global.blend)
    {
        if (m_data.get_speed() > 0)
        {
            m_data.global.blend->speed = m_data.get_speed(); // TODO: make factor
        }
        else
        {
            m_data.global.blend->speed = m_saved_global_speed;
        }
    }
}

void CControlAnimation::play_part(SAnimationPart& part, PlayCallback callback)
{
    VERIFY(part.get_motion().valid());

    CMotionDef* motion_def = m_skeleton_animated->LL_GetMotionDef(part.get_motion());
    u16 bone_or_part = motion_def ? motion_def->bone_or_part : u16(-1);
    if (bone_or_part == u16(-1))
        bone_or_part = m_skeleton_animated->LL_PartID("default");

    // initialize synchronization of prev and current animation: of those that repeat by themselves, not of a gait that is
    // kept going round
    float pos = -1.f;
    CMotionDef* const before = part.blend ? m_skeleton_animated->LL_GetMotionDef(part.blend->motionID) : nullptr;
    if (before && !part.blend->stop_at_end && !before->StopAtEnd())
        pos = fmod(part.blend->timeCurrent, part.blend->timeTotal) / part.blend->timeTotal;

    const std::optional<CycleStart> start = std::exchange(part.start, std::nullopt);
    part.blend = start ? m_skeleton_animated->PlayCycle(bone_or_part, part.get_motion(), *start, callback, this) :
                         m_skeleton_animated->LL_PlayCycle(bone_or_part, part.get_motion(), TRUE, callback, this);

    // synchronize prev and current animations
    if (!start && (pos > 0) && part.blend && !part.blend->stop_at_end)
    {
        part.blend->timeCurrent = part.blend->timeTotal * pos;
    }

    part.passed = part.blend ? part.blend->timeCurrent / part.blend->timeTotal : 0.f;
    part.actual = true;
    AiTrace::put(AiTrace::Event::Motion, m_object->ID(), part.get_motion().val(), bone_or_part);

    m_man->notify(ControlCom::eventAnimationStart, nullptr);

    if (part.blend)
        m_object->CStepManager::on_animation_start(part.get_motion(), part.blend);
}

void CControlAnimation::add_anim_event(MotionID motion, float time_perc, u32 id)
{
    // if there is already event with exact timing - return
    auto it = m_anim_events.find(motion);
    if (it != m_anim_events.end())
    {
        ANIMATION_EVENT_VEC& anim_vec = it->second;

        for (auto I = anim_vec.begin(); I != anim_vec.end(); ++I)
        {
            if (fsimilar(I->time_perc, time_perc))
                return;
        }
    }

    SAnimationEvent event;
    event.time_perc = time_perc;
    event.event_id = id;

    m_anim_events[motion].push_back(event);
}

void CControlAnimation::learn_strikes()
{
    xr_vector<strike::Row> rows;
    for (const auto& [motion, events] : m_anim_events)
    {
        for (const SAnimationEvent& event : events)
        {
            if (event.event_id != eAnimationHit)
                continue;
            float until = 1.f;
            for (const SAnimationEvent& next : events)
                if (next.event_id == eAnimationHit && next.time_perc > event.time_perc)
                    until = std::min(until, next.time_perc);
            const SAAParam& blow = m_object->anim().AA_GetParams(motion, event.time_perc);
            rows.push_back({.motion = motion,
                .time = event.time_perc,
                .until = until,
                .yaw = (blow.foh.from_yaw + blow.foh.to_yaw) / 2.f,
                .distance = blow.dist});
        }
    }
    m_strikes.learn(*m_object, rows);
}

// By the time of the motion itself, whatever its speed and however long the frame was.
void CControlAnimation::check_events(SAnimationPart& part)
{
    constexpr float all = flt_max;
    if (!part.blend)
        return;

    const CBlend& blend = *part.blend;
    const bool ended = blend.stop_at_end && blend.timeCurrent >= blend.last();
    // What another motion takes the place of shows its own no more.
    if (!ended && (!part.actual || blend.blend_state() == CBlend::eFalloff))
    {
        part.passed = all;
        return;
    }

    const float now = ended ? all : blend.timeCurrent / blend.timeTotal;
    const bool turned = !blend.stop_at_end && now < part.passed && part.passed < all;
    const float before = std::exchange(part.passed, now);
    const MotionID motion = blend.motionID;
    const auto events = m_anim_events.find(motion);
    if (events == m_anim_events.end())
        return;

    const auto come = [&](const float from, const float to) {
        for (size_t n = 0; n < events->second.size(); ++n)
        {
            const SAnimationEvent event = events->second[n];
            if (event.time_perc < from || event.time_perc >= to)
                continue;
            SAnimationSignalEventData signal(motion, event.time_perc, event.event_id);
            m_man->notify(ControlCom::eventAnimationSignal, &signal);
        }
    };
    if (!turned)
    {
        come(before, now);
        return;
    }
    come(before, all);
    come(0.f, now);
    // An attack whose clip repeats is over when it has turned, or the beast would never come out of it. A flight ends with
    // the leap.
    if (!m_strikes.leaps() && std::ranges::contains(events->second, u32(eAnimationHit), &SAnimationEvent::event_id))
        m_global_animation_end = true;
}

void CControlAnimation::check_callbacks()
{
    if (m_global_animation_end)
    {
        m_man->notify(ControlCom::eventAnimationEnd, nullptr);
        m_global_animation_end = false;
    }
}

void CControlAnimation::restart(SAnimationPart& part, const float from, PlayCallback callback)
{
    if (!part.get_motion().valid() || !part.actual)
        return;

    CMotionDef* motion_def = m_skeleton_animated->LL_GetMotionDef(part.get_motion());
    u16 bone_or_part = motion_def ? motion_def->bone_or_part : u16(-1);
    if (bone_or_part == u16(-1))
        bone_or_part = m_skeleton_animated->LL_PartID("default");

    part.blend = m_skeleton_animated->LL_PlayCycle(bone_or_part, part.get_motion(), TRUE, callback, this);
    if (!part.blend)
        return;
    part.blend->timeCurrent = from;
    part.passed = from / part.blend->timeTotal;
    m_object->CStepManager::on_animation_start(part.get_motion(), part.blend);
}

float CControlAnimation::moment() const { return m_data.global.blend ? m_data.global.blend->timeCurrent : 0.f; }

void CControlAnimation::restart(const float from)
{
    m_skeleton_animated = smart_cast<IKinematicsAnimated*>(m_object->Visual());
    learn_strikes();

    restart(m_data.global, from, global_animation_end_callback);
    // On another model a strike that lasts goes on; from its beginning it is another one.
    if (from > 0.f)
        m_strikes.go_on(m_data.global.blend);
}

// get motion time, when just MotionID available
float CControlAnimation::motion_time(MotionID motion_id, IRenderVisual* visual)
{
    IKinematicsAnimated* skeleton_animated = smart_cast<IKinematicsAnimated*>(visual);
    VERIFY(skeleton_animated);
    return skeleton_animated->get_animation_length(motion_id);
}
