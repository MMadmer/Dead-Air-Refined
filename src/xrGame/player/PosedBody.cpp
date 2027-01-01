// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "player/PosedBody.h"

#include "Include/xrRender/Kinematics.h"
#include "object/IKLimbsController.h"
#include "player/BodyMotion.h"
#include "player/PlayerData.h"

namespace
{
// The chain from the hips up, the head with it.
constexpr shared_str PlayerBonesData::* back[] = {&PlayerBonesData::spine, &PlayerBonesData::spine1,
    &PlayerBonesData::spine2, &PlayerBonesData::neck, &PlayerBonesData::head};
constexpr shared_str PlayerBonesData::* feet[] = {&PlayerBonesData::foot_left, &PlayerBonesData::foot_right};

// configs\engine\body_motions.ltx
struct PosedBodyData
{
    std::array<float, std::size(back)> head_nod;

    void Read(const Tuning::Section& in) { in(head_nod, "head_nod"); }
};
const Tuning::Table<PosedBodyData> g_posed_body{"engine_posed_body"};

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
    const u16 hips = skeleton.LL_BoneID(g_player_bones->pelvis);
    if (hips == BI_NONE)
        return 0.f;
    Fvector place;
    model.transform_tiny(place, skeleton.LL_GetTransform(hips).c);
    return place.sub(body.c).dotproduct(body.k);
}

Fvector PosedBody::NeckOverHips(IKinematics& skeleton, const Fmatrix& model)
{
    const u16 hips = skeleton.LL_BoneID(g_player_bones->pelvis), neck = skeleton.LL_BoneID(g_player_bones->neck);
    Fvector way{};
    if (hips != BI_NONE && neck != BI_NONE)
        model.transform_dir(way, skeleton.LL_GetTransform(neck).c - skeleton.LL_GetTransform(hips).c);
    return way;
}

void PosedBody::Declare(IKinematics& skeleton)
{
    static_assert(std::size(back) == back_bones);
    const PlayerBonesData& names = *g_player_bones;
    xr_vector<Fmatrix> stand;
    skeleton.LL_GetBindTransform(stand);
    // A model may be made with its back to where its motions turn it.
    const u16 left = skeleton.LL_BoneID(names.foot_left), right = skeleton.LL_BoneID(names.foot_right);
    const bool turned_back = left != BI_NONE && right != BI_NONE && stand[left].c.x > stand[right].c.x;
    const Fmatrix faces = Fmatrix().rotateY(turned_back ? PI : 0.f);
    for (Fmatrix& bone : stand)
        bone.mulA_43(faces);
    const auto turn_of = [&](const shared_str& name) {
        const u16 bone = skeleton.LL_BoneID(name);
        Fmatrix turn = bone == BI_NONE ? Fidentity : stand[bone];
        turn.c = {};
        return turn;
    };
    m_hips_stand = turn_of(names.pelvis);
    for (size_t side = 0; side < std::size(feet); ++side)
        m_feet_stand[side] = turn_of(names.*feet[side]);

    m_hips = skeleton.AddLayer({.bone = skeleton.LL_BoneID(names.pelvis), .kind = poses::LayerKind::ModelPlace});
    // The motions under a roll are those of a crouch, bent the way a roll is not: the back has nothing of them.
    for (size_t i = 0; i < back_bones; ++i)
    {
        const u16 bone = skeleton.LL_BoneID(names.*back[i]);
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
    skeleton.SetLayer(m_hips, put(in_model, pose.hips, m_hips_stand));
    skeleton.WeighLayer(m_hips, weight);
    constexpr float share = 1.f / float(back_bones);
    for (size_t i = 0; i < back_bones; ++i)
    {
        const Vertebra& bone = m_back[i];
        if (!bone.layer)
            continue;
        const Fmatrix bend = turned(pose.curl * share + pose.nod * g_posed_body->head_nod[i], 0.f, pose.twist * share);
        Fmatrix bent = Fmatrix().mul_43(bend, bone.stand);
        bent.c = bone.stand.c;
        const Fmatrix place = Fmatrix().mul_43(bone.below, bent);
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
        hold(foot, put(body, pose.feet[side], m_feet_stand[side]));
        holds.turned |= u8(1 << foot);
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
