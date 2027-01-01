#include "StdAfx.h"
#include "object/animation_movement_controller.h"

#include "Include/xrRender/Kinematics.h"
#include "xrEngine/game_object_space.h"
#include "xrCore/Animation/AnimationBlendSettings.hpp"
#include "xrCore/Animation/Gait.h"
#include "xrCore/BoneSet.h"
#include "xrCore/Tuning.h"
#include "Common/Noncopyable.hpp"

#include <algorithm>
#include <array>

namespace
{
// configs\engine\motion_way.ltx
struct MotionWay
{
    float longest_bend, shortest_bend, looked_at_every;
    float pelvis_share, turn_arm, unseen;

    void Read(const Tuning::Section& in)
    {
        in(longest_bend, "longest_bend");
        in(shortest_bend, "shortest_bend");
        in(looked_at_every, "looked_at_every", EPS_L);
        in(pelvis_share, "pelvis_share");
        in(turn_arm, "turn_arm");
        in(unseen, "unseen");
    }
};
const Tuning::Table<MotionWay> g_motion_way{"engine_motion_way"};

// What nobody sees is not brought together.
bool as_one(const Fmatrix& a, const Fmatrix& b)
{
    const float apart = g_motion_way->unseen;
    return a.c.distance_to(b.c) < apart && a.i.distance_to(b.i) < apart && a.k.distance_to(b.k) < apart;
}
} // namespace

animation_movement_controller::animation_movement_controller(
    Fmatrix* _pObjXForm, const Fmatrix& inital_pose, IKinematics* _pKinematicsC, const BlendRef& b)
    : m_pObjXForm(*_pObjXForm), m_startObjXForm(inital_pose), m_own_start(inital_pose),
      m_poses_blending(Fidentity, Fidentity, -1.f), m_pKinematicsC(_pKinematicsC),
      m_pKinematicsA(smart_cast<IKinematicsAnimated*>(_pKinematicsC)), m_control_blend(b)
{
    VERIFY(_pKinematicsC);
    VERIFY(m_pKinematicsA);
    VERIFY(_pObjXForm);
    VERIFY(b);

    const u16 root = m_pKinematicsC->LL_GetBoneRoot();
    m_still_root = m_pKinematicsC->AddLayer({.bone = root, .kind = poses::LayerKind::ModelPlace});
    m_pKinematicsC->LL_GetBoneInstance(root).mTransform = Fidentity;
    m_pKinematicsA->SetBlendDestroyCallback(this);
    m_pKinematicsC->CalculateBones_Invalidate();
    m_pKinematicsC->CalculateBones(TRUE);
    begin_nearing();
}

animation_movement_controller::~animation_movement_controller()
{
    if (m_still_root)
        deinitialize();
}

void animation_movement_controller::deinitialize()
{
    m_pKinematicsC->RemoveLayer(m_still_root);
    m_pKinematicsA->SetBlendDestroyCallback(nullptr);
    m_control_blend = {};
}

bool animation_movement_controller::IsBlending() const
{
    return m_control_blend && m_control_blend->blend_state() == CBlend::eAccrue &&
        m_control_blend->blendPower - EPS > m_control_blend->blendAmount;
}

Fmatrix animation_movement_controller::root_at(const float seconds) const
{
    Fmatrix place;
    m_pKinematicsA->LL_MotionPlace(m_control_blend->motionID, seconds, 0, place);
    return place;
}

Fmatrix animation_movement_controller::place_at(const float seconds) const
{
    const Fmatrix root = root_at(seconds);
    Fmatrix led = Fmatrix().mul_43(m_startObjXForm, root);
    if (!nearing_at(seconds))
        return led;
    if (m_nearing == Nearing::Pulled)
    {
        m_poses_blending.pose(led, seconds);
        return led;
    }
    Fmatrix own = Fmatrix().mul_43(m_own_start, root);
    poses::blend(own, led, m_way_bend.closed(seconds));
    return own;
}

// A motion that repeats comes to the way in its first turn: its time does not go back within one.
bool animation_movement_controller::nearing_at(const float seconds) const
{
    switch (m_nearing)
    {
    case Nearing::Bent: return seconds >= m_seen && seconds < m_way_bend.done_at();
    case Nearing::Pulled: return seconds >= m_seen && !m_poses_blending.target_reached(seconds);
    default: return false;
    }
}

void animation_movement_controller::ObjStartXform(Fmatrix& m) const
{
    const float now = m_control_blend ? m_control_blend->timeCurrent : 0.f;
    if (m_control_blend && nearing_at(now))
        m.mul_43(place_at(now), Fmatrix().invert(root_at(now)));
    else
        m.set(m_startObjXForm);
}

void animation_movement_controller::OnFrame()
{
    VERIFY(IsActive());

    const float now = m_control_blend->timeCurrent;
    m_pObjXForm.set(place_at(now));
    if (nearing_at(now))
        m_seen = now;
    else
        m_nearing = Nearing::Done;
}

void animation_movement_controller::NewBlend(const BlendRef& B, const Fmatrix& new_matrix, bool local_animation)
{
    VERIFY(IsActive());

    bool still_nearing = nearing_at(m_control_blend->timeCurrent);

    if (stopped)
    {
        m_startObjXForm.set(new_matrix);
        still_nearing = true;
        stopped = false;
    }
    else if (local_animation)
    {
        // The next motion goes on from where the last frame of this one brings the object.
        m_startObjXForm.mulB_43(root_at(m_control_blend->timeTotal - SAMPLE_SPF));
    }

    m_control_blend = B;
    m_nearing = Nearing::Done;
    if (still_nearing)
        begin_nearing();
}

bool animation_movement_controller::IsActive() const { return bool(m_control_blend); }
void animation_movement_controller::BlendDestroy(const BlendRef& motion)
{
    if (m_control_blend == motion)
        deinitialize();
}

void animation_movement_controller::stop() { stopped = true; }

void animation_movement_controller::begin_nearing()
{
    VERIFY(IsActive());
    m_nearing = Nearing::Done;
    m_seen = m_control_blend->timeCurrent;

    const float pulled_for = AnimationBlend::g_times->movement_blend_fraction * m_control_blend->timeTotal;
    if (pulled_for <= EPS_S || as_one(m_pObjXForm, Fmatrix().mul_43(m_startObjXForm, root_at(m_seen))))
        return;
    if (bend_way())
    {
        m_nearing = Nearing::Bent;
        return;
    }
    m_poses_blending = poses_blending(m_pObjXForm, Fmatrix().mul_43(m_startObjXForm, root_at(pulled_for)), pulled_for);
    m_nearing = Nearing::Pulled;
}

bool animation_movement_controller::bend_way()
{
    const float begins = m_seen;
    // A motion that stops at its end stands on the last moment before it.
    const float ends = std::min(m_control_blend->timeTotal - END_EPS, begins + g_motion_way->longest_bend);
    if (ends - begins < g_motion_way->shortest_bend)
        return false;

    m_own_start.mul_43(m_pObjXForm, Fmatrix().invert(root_at(begins)));
    const Fmatrix at_the_end = root_at(ends);
    if (!WayBend::reaches(
            Fmatrix().mul_43(m_own_start, at_the_end), Fmatrix().mul_43(m_startObjXForm, at_the_end)))
        return false;

    // Of a model that did not tell its legs, the root and a point before it, which moves when the body turns.
    const gait::Legs* const legs = m_pKinematicsA->LL_Legs();
    const u32 feet = legs ? u32(legs->legs.size()) : 0;
    using Points = std::array<Fvector, gait::most_feet + 1>;
    const auto points_at = [&](const float seconds)
    {
        Points points{};
        if (feet)
        {
            Fmatrix places[BoneSet::capacity];
            m_pKinematicsA->LL_MotionPose(m_control_blend->motionID, seconds, places);
            for (u32 i = 0; i < feet; ++i)
                points[i] = places[legs->legs[i].foot].c;
            points[feet] = places[legs->pelvis != BI_NONE ? legs->pelvis : legs->root].c;
        }
        else
        {
            const Fmatrix root = root_at(seconds);
            points[0] = root.c;
            root.transform_tiny(points[1], Fvector().set(0.f, 0.f, g_motion_way->turn_arm));
        }
        return points;
    };

    const u32 count = clampr(u32(iCeil((ends - begins) / g_motion_way->looked_at_every)), 1u, WayBend::most_pieces);
    const float piece = (ends - begins) / float(count);
    std::array<float, WayBend::most_pieces> speeds{};
    Points before = points_at(begins);
    for (u32 k = 0; k < count; ++k)
    {
        const Points now = points_at(begins + piece * float(k + 1));
        float gone = 0.f;
        if (feet)
        {
            for (u32 i = 0; i < feet; ++i)
                gone += now[i].distance_to(before[i]) / float(feet);
            gone += now[feet].distance_to(before[feet]) * g_motion_way->pelvis_share;
        }
        else
            gone = (now[0].distance_to(before[0]) + now[1].distance_to(before[1])) * 0.5f;
        speeds[k] = gone / piece;
        before = now;
    }
    return m_way_bend.set(begins, ends, {speeds.data(), count});
}
