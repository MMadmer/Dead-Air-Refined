// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "creature/ai/monsters/body_bend.h"
#include "Include/xrRender/Kinematics.h"
#include "xrCore/Animation/Bone.hpp"

namespace
{
constexpr float most_way = PI * 35.f / 180.f; // of the spine and the head together
constexpr float most_aside = PI / 3.f, most_up = PI / 6.f; // of the neck
constexpr float most_stoop = PI / 4.f; // of the back
constexpr float out_of_sight = PI * 100.f / 180.f; // the neck does not even try
constexpr float spine_share = 0.4f, neck_share = 0.4f;
constexpr float body_frequency = 2.f, neck_frequency = 2.5f;

void bring(springs::State<float>& state, const float goal, const float frequency, const float seconds)
{
    springs::swing(state, goal, frequency, 1.f, seconds);
    // A body at rest has the same pose in every frame.
    if (fis_zero(goal) && std::abs(state.value) < 0.0005f && std::abs(state.speed) < 0.001f)
        state = {};
}
} // namespace

void BodyBend::take(IKinematicsAnimated* model, const pcstr head, const MotionID stance)
{
    IKinematics* const taken = model ? model->dcast_PKinematics() : nullptr;
    if (taken && taken == m_bones)
    {
        m_bones->RemoveLayer(m_turn);
        m_bones->RemoveLayer(m_shift);
        for (Part& part : m_parts)
            m_bones->RemoveLayer(part.layer);
    }
    *this = BodyBend();
    if (!taken || !stance.valid())
        return;
    IKinematics& bones = *taken;
    const u16 root = bones.LL_GetBoneRoot(), end = bones.LL_BoneID(head);
    if (end == BI_NONE || root == BI_NONE)
        return;

    // From the head down to the root.
    svector<u16, 16> chain;
    for (u16 bone = end; bone != BI_NONE && chain.size() < 16; bone = bones.LL_GetData(bone).GetParentID())
        chain.push_back(bone);
    if (chain.back() != root || chain.size() < 2)
        return;

    xr_vector<Fmatrix> places(bones.LL_BoneCount());
    model->LL_MotionPose(stance, 0.f, places);
    const Fvector bottom = places[root].c;
    m_head = places[end].c;
    m_height = _max(bottom.y, 0.f);
    const Fvector way = Fvector().sub(m_head, bottom);
    m_four_legs = way.z > std::abs(way.y);

    // The pelvis stands where the root does: the legs hang on it, and it is no part of the spine.
    u32 spine = 0;
    for (u32 i = 2; i < chain.size() && places[chain[i]].c.distance_to(bottom) > 0.05f; ++i)
        ++spine;

    m_bones = &bones;
    m_turn = bones.AddLayer({.bone = root, .kind = poses::LayerKind::ModelTurn});
    m_shift = bones.AddLayer({.bone = root, .kind = poses::LayerKind::ModelShift});
    const auto add = [&](const u16 bone, const float way_share, const float look_share, const float stoop_share) {
        if (m_parts.size() < 8)
        {
            const poses::LayerId layer = bones.AddLayer({.bone = bone, .kind = poses::LayerKind::ModelTurn});
            m_parts.push_back({layer, way_share, look_share, stoop_share});
        }
    };
    const bool neck = chain[1] != root && places[chain[1]].c.distance_to(bottom) > 0.05f;
    const float of_spine = m_four_legs && spine ? spine_share : 0.f, of_head = m_four_legs ? 1.f - of_spine : 0.f;
    add(chain[0], neck ? of_head * 0.5f : of_head, neck ? 1.f - neck_share : 1.f, 0.f);
    if (neck)
        add(chain[1], of_head * 0.5f, neck_share, 0.f);
    const u32 bent = _min(spine, 6u);
    for (u32 i = 0; i < bent; ++i)
        add(chain[2 + i], of_spine / float(bent), 0.f, 1.f / float(bent));
}

void BodyBend::update(const Wish& wish, const float seconds)
{
    if (!m_bones || seconds <= 0.f)
        return;

    const float way = m_four_legs ? clampr(wish.way, -most_way, most_way) : 0.f;
    float aside = 0.f, up = 0.f;
    if (wish.look)
    {
        const float yaw = std::atan2(wish.look->x, wish.look->z);
        if (std::abs(yaw) < out_of_sight)
        {
            aside = clampr(yaw, -most_aside, most_aside) - way;
            up = clampr(std::atan2(wish.look->y, std::hypot(wish.look->x, wish.look->z)), -most_up, most_up);
        }
    }
    // The angle at the hips that takes what strikes down to where it is wanted.
    float stoop = 0.f;
    if (wish.stoop)
    {
        const float over_hips = wish.stoop->height - m_height, ahead = _max(wish.stoop->ahead, EPS_L);
        const float arm = std::hypot(over_hips, ahead);
        stoop = std::atan2(over_hips, ahead) - std::asin(clampr((wish.stoop->wanted - m_height) / arm, -1.f, 1.f));
        stoop = clampr(stoop, 0.f, most_stoop);
    }
    bring(m_stoop, stoop, body_frequency, seconds);
    bring(m_lean, wish.lean, body_frequency, seconds);
    bring(m_way, way, body_frequency, seconds);
    bring(m_aside, aside, neck_frequency, seconds);
    bring(m_up, up, neck_frequency, seconds);

    const float lean = m_lean.value;
    m_bones->SetLayer(m_turn, Fmatrix().rotateZ(-lean));
    m_bones->SetLayer(
        m_shift, Fmatrix().translate(m_height * std::sin(lean), m_height * (std::cos(lean) - 1.f), 0.f));
    for (const Part& part : m_parts)
    {
        m_bones->SetLayer(part.layer,
            Fmatrix().setHPB(-(m_way.value * part.way + m_aside.value * part.look),
                m_up.value * part.look - m_stoop.value * part.stoop, 0.f));
    }
}
