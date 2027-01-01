// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "object/dying_muscles.h"

#include "base/Hit.h"
#include "Include/xrRender/Kinematics.h"
#include "xrCore/Animation/Bone.hpp"
#include "xrCore/Memory/Scratch.h"
#include "xrEngine/device.h"
#include "xrPhysics/PhysicsShell.h"

#include <algorithm>
#include <cmath>

namespace
{
float left_of(float passed, float lasts)
{
    if (passed >= lasts)
        return 0.f;
    const float gone = std::max(passed, 0.f) / lasts;
    return 1.f - gone * gone * (3.f - 2.f * gone);
}
} // namespace

struct dying_muscles::Data
{
    struct Named
    {
        shared_str name;
        Limb limb;
    };

    Giving by_body, by_leg, at_once, of_heavy;
    float legs_before, arms_after;
    float heavy_from, man;
    float trunk_torque, neck_torque, leg_torque, arm_torque;
    float looks_a_second;
    xr_vector<Named> begins; // where the limbs do

    void Read(const Tuning::Section& in)
    {
        const auto giving = [&in](Giving& how, const pcstr key) {
            std::array<float, 3> read{};
            in(read, key);
            how = {read[0], read[1], read[2]};
        };
        giving(by_body, "by_body");
        giving(by_leg, "by_leg");
        giving(at_once, "at_once");
        giving(of_heavy, "of_heavy");
        in(legs_before, "legs_before");
        in(arms_after, "arms_after");
        in(heavy_from, "heavy_from");
        in(man, "man", EPS_L);
        in(trunk_torque, "trunk_torque");
        in(neck_torque, "neck_torque");
        in(leg_torque, "leg_torque");
        in(arm_torque, "arm_torque");
        in(looks_a_second, "looks_a_second", 1.f);
        const auto named = [&](const Limb limb, const pcstr key) {
            xr_vector<shared_str> bones;
            in(bones, key);
            for (const shared_str& bone : bones)
                begins.push_back({bone, limb});
        };
        named(Limb::Neck, "neck");
        named(Limb::LeftLeg, "left_leg");
        named(Limb::RightLeg, "right_leg");
        named(Limb::LeftArm, "left_arm");
        named(Limb::RightArm, "right_arm");
    }
};
const Tuning::Table<dying_muscles::Data> dying_muscles::nature{"engine_dying_muscles"};

float dying_muscles::Motion::moment(float passed) const
{
    const float time = std::max(at + speed * passed, 0.f);
    return stops || last <= 0.f ? std::min(time, last) : std::fmod(time, last);
}

dying_muscles::Motion dying_muscles::playing(IKinematicsAnimated& model, u32 part)
{
    // Of the motions that go over into one another it is the one that comes in.
    BlendRef main;
    float most = 0.f;
    for (u32 i = 0; i < model.LL_PartBlendsCount(part); ++i)
    {
        const BlendRef blend = model.LL_PartBlend(part, i);
        if (!blend || blend->channel)
            continue;
        const float counts = blend->blendAmount + (blend->blend_state() == CBlend::eAccrue ? 1.f : 0.f);
        if (main && counts < most)
            continue;
        main = blend;
        most = counts;
    }
    if (!main)
        return {};
    return {.id = main->motionID, .at = main->timeCurrent, .speed = main->playing ? main->speed : 0.f,
        .last = main->last(), .stops = main->stop_at_end, .in_place = main->in_place};
}

void dying_muscles::look(IKinematicsAnimated& model, const SHit* hit)
{
    stop();
    IKinematics& bones = *model.dcast_PKinematics();
    bones.CalculateBones();
    m_model = &model;
    const u16 count = bones.LL_BoneCount();

    const xr_vector<Data::Named>& named = nature->begins;
    const ScratchScope scope;
    ScratchVector<u16> begins(scope);
    begins.resize(named.size());
    std::ranges::transform(named, begins.begin(), [&](const Data::Named& limb) { return bones.LL_BoneID(limb.name); });
    ScratchVector<u8> parts(scope);
    parts.resize(count);
    std::ranges::fill(parts, u8(-1));
    for (u16 part = 0; part < MAX_PARTS; ++part)
    {
        m_motions[part] = playing(model, part);
        if (m_motions[part].id.valid())
            for (const u32 bone : model.partitions().part(part).bones)
                parts[bone] = u8(part);
    }

    m_bones.reserve(count);
    for (u16 bone = 0; bone < count; ++bone)
        if (bones.GetBoneData(bone).GetParentID() == BI_NONE)
            m_bones.push_back({.bone = bone, .part = parts[bone]});
    for (size_t next = 0; next < m_bones.size(); ++next)
    {
        Bone& hung = m_bones[next];
        if (const auto limb = std::ranges::find(begins, hung.bone); limb != begins.end())
            hung.limb = named[limb - begins.begin()].limb;
        const u16 parent = hung.bone;
        const Limb limb = hung.limb;
        const IBoneData& data = bones.GetBoneData(parent);
        for (u16 child = 0; child < data.GetNumChildren(); ++child)
        {
            const u16 bone = data.GetChild(child).GetSelfID();
            m_bones.push_back({.bone = bone, .parent = parent, .part = parts[bone], .limb = limb});
        }
    }

    const auto in_parent = [](const Fmatrix* places, const Bone& bone) {
        return bone.parent == BI_NONE ? places[bone.bone] :
                                        Fmatrix().mul_43(Fmatrix().invert(places[bone.parent]), places[bone.bone]);
    };
    ScratchVector<Fmatrix> seen(scope), clip(scope);
    seen.resize(count);
    clip.resize(count);
    for (u16 bone = 0; bone < count; ++bone)
        seen[bone] = bones.LL_GetTransform(bone);
    for (Bone& bone : m_bones)
        bone.from_motion = in_parent(seen.data(), bone);
    m_root = m_bones.front().from_motion.c;
    for (u16 part = 0; part < MAX_PARTS; ++part)
    {
        const Motion& motion = m_motions[part];
        if (!motion.id.valid())
            continue;
        model.LL_MotionPose(motion.id, motion.moment(0.f), clip, part);
        for (Bone& bone : m_bones)
            if (bone.part == part)
                bone.from_motion.mulB_43(Fmatrix().invert(in_parent(clip.data(), bone)));
    }

    m_struck = Limb::Trunk;
    m_at_once = false;
    if (!hit)
        return;
    if (const auto bone = std::ranges::find(m_bones, hit->bone(), &Bone::bone); bone != m_bones.end())
        m_struck = bone->limb;
    m_at_once = m_struck == Limb::Neck || hit->type() == ALife::eHitTypeExplosion;
}

void dying_muscles::pose(float passed, std::span<Fmatrix> places) const
{
    const ScratchScope scope;
    ScratchVector<Fmatrix> clips(scope);
    clips.resize(places.size() * MAX_PARTS);
    const auto clip_of = [&](u32 part) { return clips.data() + part * places.size(); };
    for (u16 part = 0; part < MAX_PARTS; ++part)
        if (const Motion& motion = m_motions[part]; motion.id.valid())
            m_model->LL_MotionPose(motion.id, motion.moment(passed), {clip_of(part), places.size()}, part);

    for (const Bone& bone : m_bones)
    {
        Fmatrix place = bone.from_motion;
        const bool moves = bone.part < MAX_PARTS;
        if (moves)
        {
            const Fmatrix* const clip = clip_of(bone.part);
            if (bone.parent != BI_NONE)
                place.mulB_43(Fmatrix().invert(clip[bone.parent]));
            place.mulB_43(clip[bone.bone]);
        }
        if (bone.parent != BI_NONE)
        {
            places[bone.bone].mul_43(places[bone.parent], place);
            continue;
        }
        // The way over the ground is the creature's own, and none is made where a motion begins anew.
        if (moves && (m_motions[bone.part].in_place || m_motions[bone.part].turned_over(passed)))
            place.c.set(m_root.x, place.c.y, m_root.z);
        places[bone.bone] = place;
    }
}

float dying_muscles::torque_of(Limb limb)
{
    switch (limb)
    {
    case Limb::Trunk: return nature->trunk_torque;
    case Limb::Neck: return nature->neck_torque;
    case Limb::LeftLeg:
    case Limb::RightLeg: return nature->leg_torque;
    default: return nature->arm_torque;
    }
}

float dying_muscles::lasts(Limb limb) const
{
    switch (limb)
    {
    case Limb::Trunk:
    case Limb::Neck: return m_giving->lasts;
    case Limb::LeftLeg:
    case Limb::RightLeg: return m_giving->lasts - nature->legs_before;
    default: return m_giving->lasts + nature->arms_after;
    }
}

void dying_muscles::hold(CPhysicsShell& shell)
{
    if (!looked())
        return;
    const float mass = shell.getMass();
    const bool leg = m_struck == Limb::LeftLeg || m_struck == Limb::RightLeg;
    const Data& how = *nature;
    m_giving = m_at_once ? &how.at_once : mass > how.heavy_from ? &how.of_heavy : leg ? &how.by_leg : &how.by_body;
    m_since = Device.fTimeGlobal;
    m_weight = mass / how.man;
    update(shell);
}

void dying_muscles::fall(CPhysicsShell& shell, const Fvector& way)
{
    if (!looked())
        return;
    const float step = 1.f / nature->looks_a_second;
    {
        const ScratchScope scope;
        ScratchVector<Fmatrix> now(scope), next(scope);
        now.resize(m_bones.size());
        next.resize(m_bones.size());
        pose(0.f, now);
        pose(step, next);
        shell.start_moving(now, next, way, step);
    }
    hold(shell);
}

void dying_muscles::update(CPhysicsShell& shell)
{
    if (!m_giving)
        return;
    const float passed = Device.fTimeGlobal - m_since;
    IKinematics* const bones = shell.PKinematics();
    if (passed >= lasts(Limb::LeftArm) || !bones || bones->dcast_PKinematicsAnimated() != m_model)
    {
        shell.let_go();
        stop();
        return;
    }
    const ScratchScope scope;
    ScratchVector<Fmatrix> places(scope);
    ScratchVector<SPHMuscle> muscles(scope);
    places.resize(m_bones.size());
    muscles.resize(m_bones.size());
    pose(passed, places);
    for (const Bone& bone : m_bones)
    {
        const bool trunk = bone.limb == Limb::Trunk || bone.limb == Limb::Neck;
        const bool hangs = !trunk && bone.limb == m_struck;
        muscles[bone.bone] = {.frequency = trunk ? m_giving->trunk : m_giving->limbs,
            .most = torque_of(bone.limb) * m_weight, .strength = hangs ? 0.f : left_of(passed, lasts(bone.limb))};
    }
    shell.hold_pose(places, muscles);
}

void dying_muscles::stop()
{
    m_bones = {};
    m_model = nullptr;
    m_giving = nullptr;
}
