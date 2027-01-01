// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/movers.h"

#include "object/PhysicObject.h"
#include "object/ai_obstacle.h"

#include "Include/xrRender/Kinematics.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "xrCore/Animation/Bone.hpp"
#include "xrEngine/device.h"
#include "xrPhysics/PhysicsShell.h"
#include "object/GameObject.h"
#include "object/PhysicsShellHolder.h"
#include "xrCore/Tuning.h"

namespace movers
{
namespace
{
// configs\engine\moving_things.ltx
struct MovingThings
{
    shared_str leaf;
    float slowest, at_end, told_every, comes_off;
    float unboxed_width, unboxed_half_height, unboxed_half_depth;
    float poses_a_second;
    Ivector2 poses;
    float stirs;

    void Read(const Tuning::Section& in)
    {
        in(leaf, "leaf");
        in(slowest, "slowest");
        in(at_end, "at_end");
        in(told_every, "told_every");
        in(comes_off, "comes_off");
        in(unboxed_width, "unboxed_width");
        in(unboxed_half_height, "unboxed_half_height");
        in(unboxed_half_depth, "unboxed_half_depth");
        in(poses_a_second, "poses_a_second");
        in(poses, "poses", 1, 4096);
        in(stirs, "stirs");
    }
};
const Tuning::Table<MovingThings> g_moving_things{"engine_moving_things"};

xr_vector<Moving*> all;
xr_vector<const Mover*> moving;

// Where the animation alone puts a bone in the space of the object, whatever leads it now.
Fmatrix pose_of_animation(IKinematics& kinematics, u16 bone)
{
    Fmatrix result;
    kinematics.Bone_GetAnimPos(result, bone, u8(-1), true);
    return result;
}

Fobb in_space_of_object(const Fmatrix& bone, const Fobb& box)
{
    Fmatrix form;
    box.xform_get(form);
    Fobb result;
    result.xform_set(Fmatrix().mul_43(bone, form));
    result.m_halfsize = box.m_halfsize;
    return result;
}
} // namespace

Moving::Moving(CPhysicObject& object) : m_object(object), m_is_obstacle(object.is_ai_obstacle())
{
    m_mover.base = object.XFORM();
    if (object.PPhysicsShell() && (take_animation() || take_joint()))
        all.push_back(this);
}

Moving::~Moving()
{
    std::erase(all, this);
    std::erase(moving, &m_mover);
}

bool Moving::take_joint()
{
    IKinematics* kinematics = m_object.Visual() ? m_object.Visual()->dcast_PKinematics() : nullptr;
    const u16 bone = kinematics ? kinematics->LL_BoneID(g_moving_things->leaf) : BI_NONE;
    if (bone == BI_NONE || !m_object.PPhysicsShell()->get_Element(bone))
        return false;

    const CBoneData& data = kinematics->LL_GetData(bone);
    const SJointIKData& joint = data.IK_data;
    const Fmatrix rest = pose_of_animation(*kinematics, bone);
    MoverTrack track;
    track.anchor = rest.c;
    // The lower limit of the joint is the open end, as the scripts of the doors read it.
    if (joint.type == jtSlider)
    {
        track.kind = MoverTrack::Kind::Slide;
        track.axis = rest.k;
        // The limits are of the first body against the second: the leaf is the second, and the only one there is for the
        // joint when the first is fixed.
        const bool fixed_frame = m_object.PPhysicsShell()->get_ElementByStoreOrder(0)->isFixed();
        const float sign = fixed_frame ? -1.f : 1.f;
        track.from = joint.limits[0].limit.y * sign;
        track.to = joint.limits[0].limit.x * sign;
    }
    else if (joint.type == jtJoint)
    {
        int axis = 1;
        const auto range = [&joint](int i) { return joint.limits[i].limit.y - joint.limits[i].limit.x; };
        for (const int other : {0, 2})
            if (range(other) > range(axis))
                axis = other;
        track.axis = axis == 0 ? rest.i : axis == 1 ? rest.j : rest.k;
        track.from = -joint.limits[axis].limit.y;
        track.to = -joint.limits[axis].limit.x;
    }
    else
        return false;
    // One that turns freely has neither an open nor a shut place.
    if (fis_zero(track.to - track.from) || (track.kind == MoverTrack::Kind::Hinge && _abs(track.to - track.from) > PI_MUL_2 - EPS_L))
        return false;

    const SBoneShape& shape = data.shape;
    Fobb box = shape.type == SBoneShape::stBox && !shape.flags.test(SBoneShape::sfNoPhysics) ? shape.box : data.obb;
    if (fis_zero(box.m_halfsize.square_magnitude()))
    {
        box.invalidate();
        box.m_rotate.identity();
        const MovingThings& moves = *g_moving_things;
        box.m_translate.set(moves.unboxed_width * 0.5f, moves.unboxed_half_height, 0.f);
        box.m_halfsize.set(moves.unboxed_width * 0.5f, moves.unboxed_half_height, moves.unboxed_half_depth);
    }

    m_bone = bone;
    m_from_rest.invert(rest);
    m_mover.add(std::move(track), in_space_of_object(rest, box));
    return true;
}

bool Moving::take_animation()
{
    CPhysicsShell& shell = *m_object.PPhysicsShell();
    const BlendRef blend = shell.PPhysicsShellAnimator() ? m_object.anim_blend() : BlendRef{};
    if (!blend || !(blend->timeTotal > 0.f))
        return false;

    IKinematics& kinematics = *shell.PKinematics();
    IKinematicsAnimated& motions = *kinematics.dcast_PKinematicsAnimated();
    const Ivector2& poses_bounds = g_moving_things->poses;
    const u32 count =
        clampr(iCeil(blend->timeTotal * g_moving_things->poses_a_second), poses_bounds.x, poses_bounds.y) + 1;
    const float stirs = g_moving_things->stirs;
    xr_vector<u16> bones;
    for (u16 i = 0; i < shell.get_ElementsNumber(); ++i)
        bones.push_back(shell.get_ElementByStoreOrder(i)->m_SelfID);
    xr_vector<Fmatrix> poses(bones.size() * count), places(kinematics.LL_BoneCount());
    for (u32 key = 0; key < count; ++key)
    {
        motions.LL_MotionPose(
            blend->motionID, blend->timeTotal * float(key) / float(count - 1), places, blend->bone_or_part);
        for (size_t i = 0; i < bones.size(); ++i)
            poses[i * count + key] = places[bones[i]];
    }

    for (size_t i = 0; i < bones.size(); ++i)
    {
        const CBoneData& data = kinematics.LL_GetData(bones[i]);
        if (fis_zero(data.obb.m_halfsize.square_magnitude()))
            continue;
        const Fmatrix& rest = poses[i * count];
        const Fmatrix from_rest = Fmatrix().invert(rest);
        MoverTrack track{.kind = MoverTrack::Kind::Keys};
        bool goes = false;
        for (u32 key = 0; key < count; ++key)
        {
            const Fmatrix& pose = poses[i * count + key];
            goes |= !pose.i.similar(rest.i, stirs) || !pose.j.similar(rest.j, stirs) || !pose.c.similar(rest.c, stirs);
            const Fmatrix place = Fmatrix().mul_43(pose, from_rest);
            MoverTrack::Key& added = track.keys.emplace_back();
            added.turn.set(place);
            added.place = place.c;
        }
        if (goes)
            m_mover.add(std::move(track), in_space_of_object(rest, data.obb));
    }
    return valid();
}

void Moving::observe_joint()
{
    CPhysicsShell* shell = m_object.PPhysicsShell();
    CPhysicsElement* element = shell ? shell->get_Element(m_bone) : nullptr;
    if (!element)
    {
        fall_apart();
        return;
    }
    if (!element->isActive())
        return;

    const MoverTrack& track = m_mover.leaves.front().track;
    // The place of the object as its bodies have it now: its own follows them later in the frame.
    shell->get_ElementByStoreOrder(0)->GetGlobalTransformDynamic(&m_mover.base);
    m_mover.base.mulB_43(shell->ObjectInRoot());
    Fmatrix body;
    element->GetGlobalTransformDynamic(&body);
    const Fmatrix place = Fmatrix().mul_43(Fmatrix().mul_43(Fmatrix().invert(m_mover.base), body), m_from_rest);
    m_mover.phase = track.phase_of(place);

    // Broken out of its frame it is a board among others.
    Fvector held, stands;
    track.pose(m_mover.phase).transform_tiny(held, track.anchor);
    place.transform_tiny(stands, track.anchor);
    if (held.distance_to(stands) > g_moving_things->comes_off)
    {
        fall_apart();
        return;
    }

    Fvector velocity, axis;
    if (track.kind == MoverTrack::Kind::Slide)
        element->get_LinearVel(velocity);
    else
        element->get_AngularVel(velocity);
    m_mover.base.transform_dir(axis, track.axis);
    const float rate = velocity.dotproduct(axis) / (track.to - track.from);
    const bool stands_at_end = rate > 0.f ? m_mover.phase >= 1.f : m_mover.phase <= 0.f;
    const bool rests = !shell->isEnabled() || element->isFixed();
    m_mover.rate = rests || _abs(rate) < g_moving_things->slowest || stands_at_end ? 0.f : rate;

    // How long the whole way takes, from the last look at one end to the first at the other.
    const bool far_end = m_mover.phase > 0.5f;
    if ((far_end ? 1.f - m_mover.phase : m_mover.phase) < g_moving_things->at_end)
    {
        if (m_away > 0.f && far_end != m_left_far)
            m_travel = m_away;
        m_away = 0.f;
        m_left_far = far_end;
    }
    else if (!m_mover.moves())
        m_away = -1.f;
    else if (m_away >= 0.f)
        m_away += Device.fTimeDelta;
}

void Moving::fall_apart()
{
    m_mover.leaves.clear();
    m_mover.rate = 0.f;
}

// The base stays where the object was spawned: from there the animation leads the bodies, and the object goes with them.
void Moving::observe_animation()
{
    CPhysicsShell* shell = m_object.PPhysicsShell();
    const BlendRef blend = m_object.anim_blend();
    if (!shell || !shell->PPhysicsShellAnimator() || !blend || !(blend->timeTotal > 0.f))
    {
        fall_apart();
        return;
    }
    m_mover.cycle = !blend->stop_at_end && !blend->stop_at_end_callback;
    // The object plays it on in its own update, and one that is far from everybody has none.
    const bool updated = m_object.GetUpdateFrame() + 1 >= Device.dwFrame;
    m_mover.lead(blend->timeCurrent, blend->timeTotal, blend->speed, blend->playing && updated);
    if (!fis_zero(blend->speed))
        m_travel = blend->timeTotal / _abs(blend->speed);
}

void Moving::observe()
{
    if (!valid())
        return;
    const bool first = std::exchange(m_unseen, false), moved = m_mover.moves();
    if (m_bone != BI_NONE)
    {
        const CPhysicsShell* shell = m_object.PPhysicsShell();
        if (!first && !moved && shell && !shell->isEnabled())
            return;
        observe_joint();
    }
    else
        observe_animation();

    const bool ends = !valid() || (moved && !m_mover.moves() && m_mover.phase != m_told_phase);
    if (!first && !ends && _abs(m_mover.phase - m_told_phase) < g_moving_things->told_every)
        return;
    m_told_phase = m_mover.phase;
    if (!m_is_obstacle)
        return;
    // The area is worked out from the bones, and of a thing nobody sees they are as they were last seen.
    if (IKinematics* kinematics = m_object.Visual() ? m_object.Visual()->dcast_PKinematics() : nullptr)
    {
        kinematics->CalculateBones_Invalidate();
        kinematics->CalculateBones(true);
    }
    m_object.obstacle().on_move();
}

xr_unique_ptr<Moving> make(CPhysicObject& object)
{
    auto result = xr_make_unique<Moving>(object);
    if (!result->valid())
        result.reset();
    return result;
}

std::optional<float> meets(const Fvector& from, const Fvector& to, float start, float finish, const MoverWalker& walker)
{
    std::optional<float> result;
    for (const Mover* mover : moving)
        if (const std::optional<float> met = mover->meets(from, to, start, finish, walker); met && (!result || *met < *result))
            result = met;
    return result;
}

bool any_near(const Fvector& place, float distance)
{
    return std::ranges::any_of(moving, [&](const Mover* mover) { return mover->is_near(place, distance); });
}

void update()
{
    moving.clear();
    for (Moving* it : all)
    {
        it->observe();
        if (it->valid() && it->mover().moves())
            moving.push_back(&it->mover());
    }
}
} // namespace movers
