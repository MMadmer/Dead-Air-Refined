// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "player/PosedBody.h"

#include "Include/xrRender/Kinematics.h"
#include "object/IKLimbsController.h"
#include "player/BodyMotion.h"

namespace
{
constexpr pcstr hips_bone = "bip01_pelvis", neck_bone = "bip01_neck";
constexpr pcstr back[] = {"bip01_spine", "bip01_spine1", "bip01_spine2", "bip01_neck", "bip01_head"};
constexpr float of_head[] = {0.f, 0.f, 0.f, 0.4f, 0.6f}; // what each of them has of the turn of the head
constexpr pcstr feet[] = {"bip01_l_foot", "bip01_r_foot"};

Fmatrix turned(float forward, float bank = 0.f, float yaw = 0.f)
{
    Fmatrix turn;
    turn.rotation(Fvector{1.f, 0.f, 0.f}, forward);
    if (!fis_zero(bank))
    {
        Fmatrix aside;
        aside.rotation(Fvector{0.f, 0.f, 1.f}, -bank);
        turn.mulA_43(aside);
    }
    if (!fis_zero(yaw))
    {
        Fmatrix round;
        round.rotation(Fvector{0.f, 1.f, 0.f}, yaw);
        turn.mulA_43(round);
    }
    return turn;
}

// Of the bone that stands so, put there and turned, before `body`.
Fmatrix put(const Fmatrix& body, const BodyPose::Part& part, const Fmatrix& stand)
{
    Fmatrix there = Fmatrix().mul_43(turned(part.turn, part.bank, part.yaw), stand);
    there.c = part.place;
    return Fmatrix().mul_43(body, there);
}
} // namespace

float PosedBody::Ahead(IKinematics& skeleton, const Fmatrix& model, const Fmatrix& body)
{
    const u16 hips = skeleton.LL_BoneID(hips_bone);
    if (hips == BI_NONE)
        return 0.f;
    Fvector place;
    model.transform_tiny(place, skeleton.LL_GetTransform(hips).c);
    return place.sub(body.c).dotproduct(body.k);
}

Fvector PosedBody::NeckOverHips(IKinematics& skeleton, const Fmatrix& model)
{
    const u16 hips = skeleton.LL_BoneID(hips_bone), neck = skeleton.LL_BoneID(neck_bone);
    Fvector way{};
    if (hips != BI_NONE && neck != BI_NONE)
        model.transform_dir(way, skeleton.LL_GetTransform(neck).c - skeleton.LL_GetTransform(hips).c);
    return way;
}

void PosedBody::Declare(IKinematics& skeleton)
{
    static_assert(std::size(back) == back_bones);
    xr_vector<Fmatrix> stand;
    skeleton.LL_GetBindTransform(stand);
    // A model may be made with its back to where its motions turn it.
    const u16 left = skeleton.LL_BoneID(feet[BodyPose::Left]), right = skeleton.LL_BoneID(feet[BodyPose::Right]);
    const bool turned_back = left != BI_NONE && right != BI_NONE && stand[left].c.x > stand[right].c.x;
    const Fmatrix faces = Fmatrix().rotateY(turned_back ? PI : 0.f);
    for (Fmatrix& bone : stand)
        bone.mulA_43(faces);
    const auto turn_of = [&](pcstr name) {
        const u16 bone = skeleton.LL_BoneID(name);
        Fmatrix turn = bone == BI_NONE ? Fidentity : stand[bone];
        turn.c = {};
        return turn;
    };
    m_hips_stand = turn_of(hips_bone);
    for (size_t side = 0; side < std::size(feet); ++side)
        m_feet_stand[side] = turn_of(feet[side]);

    m_hips = skeleton.AddLayer({.bone = skeleton.LL_BoneID(hips_bone), .kind = poses::LayerKind::ModelPlace});
    // The motions under a roll are those of a crouch, bent the way a roll is not: the back has nothing of them.
    for (size_t i = 0; i < back_bones; ++i)
    {
        const u16 bone = skeleton.LL_BoneID(back[i]);
        m_back[i] = {};
        const u16 below = bone == BI_NONE ? BI_NONE : skeleton.LL_GetData(bone).GetParentID();
        if (below == BI_NONE)
            continue;
        m_back[i] = {skeleton.AddLayer({.bone = bone, .kind = poses::LayerKind::ParentPlace}),
            Fmatrix().invert(stand[below]), stand[bone]};
    }
    m_shown = true;
}

void PosedBody::Show(IKinematics& skeleton, CIKLimbsController* limbs, const Fmatrix& model, const Fmatrix& body,
    const BodyPose& pose, float weight)
{
    if (!m_shown)
        Declare(skeleton);

    const Fmatrix in_model = Fmatrix().mul_43(Fmatrix().invert(model), body);
    const Fmatrix hips = put(in_model, pose.hips, m_hips_stand);
    skeleton.SetLayer(m_hips, hips);
    skeleton.WeighLayer(m_hips, pose.sits ? 0.f : weight);
    constexpr float share = 1.f / float(back_bones);
    for (size_t i = 0; i < back_bones; ++i)
    {
        const Vertebra& bone = m_back[i];
        if (!bone.layer)
            continue;
        const Fmatrix bend = turned(pose.curl * share + pose.nod * of_head[i], pose.lean * share + pose.tilt * of_head[i],
            pose.twist * share + pose.shake * of_head[i]);
        Fmatrix bent = Fmatrix().mul_43(bend, bone.stand);
        bent.c = bone.stand.c;
        Fmatrix place = Fmatrix().mul_43(bone.below, bent);
        // The hips are left to his motions, and the back stands on them as if they were those of the pose.
        if (!i && pose.sits)
        {
            Fmatrix under = Fmatrix().invert(skeleton.LL_GetTransform(skeleton.LL_BoneID(hips_bone)));
            under.mulB_43(hips);
            under.c = {};
            const Fvector joint = place.c;
            place = Fmatrix().mul_43(under, place);
            place.c = joint;
        }
        skeleton.SetLayer(bone.layer, place);
        // Hands that hold something hang on the back of the motion that holds it.
        skeleton.WeighLayer(bone.layer, pose.hands_are_free ? weight : 0.f);
    }

    if (!limbs)
        return;
    LimbHolds holds;
    holds.weight = weight;
    const auto hold = [&holds](LimbHolds::Limb limb, const Fmatrix& place) {
        holds.places[limb] = place;
        holds.held |= u8(1 << limb);
    };
    for (const auto& [side, foot, hand] : {std::tuple{BodyPose::Left, LimbHolds::LeftFoot, LimbHolds::LeftHand},
             std::tuple{BodyPose::Right, LimbHolds::RightFoot, LimbHolds::RightHand}})
    {
        if (!pose.sits)
        {
            hold(foot, put(body, pose.feet[side], m_feet_stand[side]));
            holds.turned |= u8(1 << foot);
        }
        if (pose.hands_are_free)
        {
            hold(hand, put(body, {pose.hands[side]}, Fidentity));
            if (pose.wrists_follow)
                holds.led |= u8(1 << hand);
        }
    }
    limbs->Hold(holds);
}

void PosedBody::Leave(IKinematics* skeleton, CIKLimbsController* limbs)
{
    if (!std::exchange(m_shown, false))
        return;
    if (limbs)
        limbs->Hold({});
    if (!skeleton)
        return;
    skeleton->RemoveLayer(m_hips);
    for (Vertebra& bone : m_back)
        skeleton->RemoveLayer(bone.layer);
}
