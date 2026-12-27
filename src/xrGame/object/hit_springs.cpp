// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "object/hit_springs.h"

#include "base/Hit.h"
#include "Include/xrRender/Kinematics.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "object/animation_utils.h"
#include "object/entity_alive.h"
#include "xrCore/Animation/Bone.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace
{
constexpr float degree = PI / 180.f;
constexpr float most_lean[] = {12.f * degree, 20.f * degree, 5.f * degree}; // by Part
constexpr float damping = 0.5f;
constexpr float peak = 0.546f; // how far a spring so damped goes, by its first speed and what it swings with
constexpr float up_the_chain = 0.5f; // what every next bone feels of the blow
constexpr float least_inertia = 0.05f; // kg m2
constexpr float still = 0.1f * degree, still_speed = 2.f * degree;
constexpr u8 after_the_aim = 1; // among the turns of a bone about the axes of the model

// About a point of the model, of all that hangs on a bone and of the bone.
float inertia_of(IKinematics& model, u16 bone, const Fvector& about)
{
    float inertia = 0.f;
    for (u16 hung = 0; hung < model.LL_BoneCount(); ++hung)
    {
        const IBoneData& data = model.GetBoneData(hung);
        if (data.get_mass() <= 0.f || !find_in_parents(bone, hung, model))
            continue;
        Fvector center;
        model.LL_GetTransform(hung).transform_tiny(center, data.get_center_of_mass());
        inertia += data.get_mass() * center.distance_to_sqr(about);
    }
    return std::max(inertia, least_inertia);
}

// A man swings three times a second, a boar slower, a dog faster.
float frequency_of(const IKinematics& model)
{
    float mass = 0.f;
    for (u16 bone = 0; bone < model.LL_BoneCount(); ++bone)
        mass += model.GetBoneData(bone).get_mass();
    return mass > 0.f ? std::clamp(3.f * std::cbrt(80.f / mass), 2.f, 4.f) : 3.f;
}

// The nearest bone both of them hang on.
u16 shared_parent(IKinematics& model, u16 one, u16 other)
{
    while (one != BI_NONE && !find_in_parents(one, other, model))
        one = model.GetBoneData(one).GetParentID();
    return one;
}

// A turn about the way of a vector by its length.
Fmatrix turned_by(const Fvector& turn)
{
    Fmatrix turned = Fidentity;
    const float angle = turn.magnitude();
    if (angle < EPS_S)
        return turned;
    const Fvector axis = Fvector().div(turn, angle);
    const float cosine = std::cos(angle), sine = std::sin(angle);
    for (Fvector* const side : {&turned.i, &turned.j, &turned.k})
    {
        const Fvector was = *side;
        side->mul(was, cosine);
        side->mad(Fvector().crossproduct(axis, was), sine);
        side->mad(axis, axis.dotproduct(was) * (1.f - cosine));
    }
    return turned;
}

float share_within(const Fvector& turn, float most)
{
    const float angle = turn.magnitude();
    return angle > most ? most / angle : 1.f;
}
} // namespace

void hit_springs::take_weapon(CEntityAlive& creature, IKinematics& model)
{
    int left = -1, right = -1, finger = -1;
    creature.g_WeaponBones(left, right, finger);
    if (right < 0)
        return;
    m_hands[0] = u16(right);
    m_hands[1] = left < 0 ? u16(right) : u16(left);
    m_shoulders = shared_parent(model, m_hands[0], m_hands[1]);
}

hit_springs::Bone* hit_springs::swinging(IKinematics& model, u16 bone)
{
    if (const auto known = std::ranges::find(m_bones, bone, &Bone::bone); known != m_bones.end())
        return known;
    if (m_bones.size() == most_bones)
        return nullptr;
    const auto hangs = [&](u16 hung) { return hung != BI_NONE && find_in_parents(bone, hung, model); };
    const u16 neck = model.LL_BoneID("bip01_neck");
    const bool trunk = neck == BI_NONE || (bone != neck && hangs(neck));
    const bool aims = hangs(m_hands[0]) || hangs(m_hands[1]);
    m_bones.push_back({.bone = bone, .part = trunk ? Part::Trunk : aims ? Part::Aiming : Part::Limb,
        .layer = model.AddLayer({.bone = bone, .kind = poses::LayerKind::ModelTurn, .order = after_the_aim})});
    return &m_bones.back();
}

void hit_springs::strike(CEntityAlive& creature, const SHit& hit, const bool armed)
{
    IKinematics* const model = smart_cast<IKinematics*>(creature.Visual());
    const float impulse = hit.phys_impulse();
    if (!model || impulse <= 0.f || hit.bone() >= model->LL_BoneCount())
        return;
    const u16 spine = model->LL_BoneID("bip01_spine");
    if (spine == BI_NONE)
        return;
    if (m_bones.empty())
    {
        m_frequency = frequency_of(*model);
        m_hands[0] = m_hands[1] = m_shoulders = BI_NONE;
        if (armed)
            take_weapon(creature, *model);
    }

    const Fmatrix& stands = creature.XFORM();
    const Fvector& way = hit.direction();
    const Fvector blow =
        Fvector().set(way.dotproduct(stands.i), way.dotproduct(stands.j), way.dotproduct(stands.k)).mul(impulse);
    Fvector at;
    model->LL_GetTransform(hit.bone()).transform_tiny(at, hit.bone_space_position());

    // The feet hold a leg to the ground: a blow to one turns the back over it.
    bool leg = !find_in_parents(spine, hit.bone(), *model);
    if (IKinematicsAnimated* const animated = model->dcast_PKinematicsAnimated())
        if (const gait::Legs* const legs = animated->LL_Legs())
            for (const gait::Leg& one : legs->legs)
                leg |= one.thigh != BI_NONE && find_in_parents(one.thigh, hit.bone(), *model);

    float felt = leg ? up_the_chain : 1.f;
    u16 arm = BI_NONE; // the root of the one that holds the weapon and is struck
    for (u16 bone = leg ? spine : hit.bone();; bone = model->GetBoneData(bone).GetParentID(), felt *= up_the_chain)
    {
        const Fvector& joint = model->LL_GetTransform(bone).c;
        Fvector push = Fvector().crossproduct(Fvector().sub(at, joint), blow);
        // The other hand holds the weapon too: the shoulders feel all that has come to the arm, and both arms weigh.
        if (bone == m_shoulders && arm != BI_NONE)
            push.mul(1.f / (2.f * inertia_of(*model, arm, joint)));
        else
            push.mul(felt / inertia_of(*model, bone, joint));
        if (Bone* const struck = swinging(*model, bone))
        {
            if (struck->part == Part::Aiming)
                arm = bone;
            // However hard the blow is, the bone goes no farther than its most.
            const float most = most_lean[size_t(struck->part)] * PI_MUL_2 * m_frequency / peak;
            Fvector& speed = struck->turn.speed;
            speed.add(push);
            speed.div(std::sqrt(1.f + speed.square_magnitude() / (most * most)));
        }
        if (bone == spine)
            break;
    }
}

void hit_springs::update(IKinematics& model, float seconds)
{
    if (m_bones.empty())
        return;
    std::array<Fvector, std::size(most_lean)> leans{};
    bool swings = false;
    for (Bone& bone : m_bones)
    {
        springs::swing(bone.turn, Fvector{}, m_frequency, damping, seconds);
        leans[size_t(bone.part)].add(bone.turn.value);
        swings |= bone.turn.value.magnitude() > still || bone.turn.speed.magnitude() > still_speed;
    }
    if (!swings)
        return stop(model);

    std::array<float, std::size(most_lean)> shares;
    for (size_t part = 0; part < shares.size(); ++part)
        shares[part] = share_within(leans[part], most_lean[part]);
    for (const Bone& bone : m_bones)
        model.SetLayer(bone.layer, turned_by(Fvector().mul(bone.turn.value, shares[size_t(bone.part)])));
}

void hit_springs::stop(IKinematics& model)
{
    for (Bone& bone : m_bones)
        model.RemoveLayer(bone.layer);
    m_bones.clear();
}
