// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A man in the hands of who kills him with a knife. While he is held nothing of his own moves him: neither the brain nor the
// legs nor the sight. His body goes through the clip of the kill, over whatever motion he was in, and dies out of that pose.
#include "StdAfx.h"

#include "creature/ai/stalker/stalker_held_body.h"
#include "Include/xrRender/Kinematics.h"
#include "base/ai/stalker/ai_stalker_space.h"
#include "creature/da_ai_comms.h"
#include "creature/enemy_manager.h"
#include "creature/memory_manager.h"
#include "creature/stalker_animation_manager.h"
#include "creature/stalker_movement_manager_smart_cover.h"
#include "item/Inventory.h"
#include "object/CharacterPhysicsSupport.h"
#include "object/IKLimbsController.h"
#include "object/Level.h"
#include "object/PHMovementControl.h"
#include "player/BodyClips.h"
#include "player/BodyMotion.h"
#include "player/KnifeKills.h"
#include "xrEngine/xr_level_controller.h"
#include "xrCore/Tuning.h"
#include "object/human_bones.h"

namespace
{
// configs\engine\stalker.ltx, seconds
struct HeldData
{
    float taken_in, freed_in;

    void Read(const Tuning::Section& in)
    {
        in(taken_in, "taken_in", EPS);
        in(freed_in, "freed_in", EPS);
    }
};
const Tuning::Table<HeldData> g_hold_times{"engine_stalker_held"};

constexpr u16 nobody = u16(-1);
constexpr LimbHolds::Limb feet_limbs[] = {LimbHolds::LeftFoot, LimbHolds::RightFoot};

bool hangs_on(IKinematics& skeleton, u16 bone, u16 what)
{
    while (bone != BI_NONE && bone != what)
        bone = skeleton.LL_GetData(bone).GetParentID();
    return bone == what;
}
} // namespace

void CAI_Stalker::HeldBody::Declare(IKinematics& skeleton)
{
    const xr_vector<shared_str>& bones = grip.kill->men_clips->Bones();
    places.resize(bones.size());
    joints.assign(bones.size(), {});
    for (size_t i = 0; i < joints.size(); ++i)
        joints[i].bone = skeleton.LL_BoneID(bones[i]);
    const auto joint_of = [&](u16 bone) {
        const auto found = std::ranges::find(joints, bone, &Joint::bone);
        return bone == BI_NONE || found == joints.end() ? nobody : u16(found - joints.begin());
    };
    const u16 spine_of_model = skeleton.LL_BoneID(g_human_bones->spine);
    spine = joint_of(spine_of_model);
    const shared_str feet_bones[]{g_human_bones->left_foot, g_human_bones->right_foot};
    for (size_t side = 0; side < std::size(feet); ++side)
        feet[side] = joint_of(skeleton.LL_BoneID(feet_bones[side]));
    for (Joint& joint : joints)
    {
        if (joint.bone == BI_NONE)
            continue;
        joint.below = joint_of(skeleton.LL_GetData(joint.bone).GetParentID());
        // Who sits or squats does it in a way of his own: only what is over his hips is the clip's.
        if (grip.low && !hangs_on(skeleton, joint.bone, spine_of_model))
            continue;
        joint.layer = skeleton.AddLayer({.bone = joint.bone,
            .kind = joint.below == nobody ? poses::LayerKind::ModelPlace : poses::LayerKind::ParentPlace});
    }
}

Fmatrix CAI_Stalker::HeldBody::WhereIs(u16 joint) const
{
    Fmatrix place = places[joint];
    for (u16 below = joints[joint].below; below != nobody; below = joints[below].below)
        place.mulA_43(places[below]);
    return place;
}

void CAI_Stalker::HeldBody::Show(IKinematics& skeleton, CIKLimbsController* limbs, const Fmatrix& model, float seconds)
{
    if (joints.empty())
        Declare(skeleton);
    grip.kill->men_clips->Pose(grip.kill->man_clip, seconds, grip.mirrored, places);
    const Fmatrix in_model = Fmatrix().mul_43(Fmatrix().invert(model), grip.place);
    for (size_t i = 0; i < joints.size(); ++i)
    {
        const Joint& joint = joints[i];
        if (!joint.layer)
            continue;
        Fmatrix place = places[i];
        if (joint.below == nobody)
            place.mulA_43(in_model);
        else if (grip.low && i == spine)
        {
            // It turns as it does over the hips of the clip, and stands on his own.
            place = Fmatrix().mul_43(in_model, WhereIs(spine));
            place.mulA_43(Fmatrix().invert(skeleton.LL_GetTransform(joints[joint.below].bone)));
            place.c = places[i].c;
        }
        skeleton.SetLayer(joint.layer, place);
        skeleton.WeighLayer(joint.layer, weight);
    }

    if (!limbs || grip.low)
        return;
    // The feet stand where the clip has them, and not where they would come down by his motions.
    LimbHolds holds;
    holds.weight = weight;
    for (size_t side = 0; side < std::size(feet); ++side)
    {
        if (feet[side] == nobody)
            continue;
        const u8 bit = u8(1 << feet_limbs[side]);
        holds.places[feet_limbs[side]] = Fmatrix().mul_43(grip.place, WhereIs(feet[side]));
        holds.held |= bit;
        holds.turned |= bit;
    }
    limbs->Hold(holds);
}

void CAI_Stalker::HeldBody::Leave(IKinematics* skeleton, CIKLimbsController* limbs)
{
    if (limbs)
        limbs->Hold({});
    if (!skeleton)
        return;
    for (Joint& joint : joints)
        skeleton->RemoveLayer(joint.layer);
    joints.clear();
}

KnifePrey* knife_prey(IGameObject& who) { return who.cast_stalker(); }

bool CAI_Stalker::held() const { return m_held && m_held->leaves <= 0.f; }
bool CAI_Stalker::doomed() const { return held() && m_held->grip.doomed; }
float CAI_Stalker::weight_of_hold() const { return m_held ? m_held->weight : 0.f; }

bool CAI_Stalker::can_be_held() const
{
    // Who is proof against a blade is taken as well: he gets up again.
    return g_Alive() && !m_held && !wounded() && !sitting() && !getDestroy() && Visual() && !m_pPhysicsShell;
}

bool CAI_Stalker::is_alert()
{
    return movement().mental_state() == MonsterSpace::eMentalStateDanger || memory().enemy().selected();
}

void CAI_Stalker::hold(const Grip& grip)
{
    m_held = std::make_unique<HeldBody>(HeldBody{.grip = grip});
    if (animation_movement_controlled())
        destroy_anim_mov_ctrl();
    CPHMovementControl& legs = *character_physics_support()->movement();
    legs.SetVelocity(Fvector{0.f, 0.f, 0.f});
    // Who holds him stands within his box and would push him away.
    legs.DisableCharacter();
    inventory().Action(kWPN_FIRE, CMD_STOP);
    sound().remove_active_sounds(u32(StalkerSpace::eStalkerSoundMaskAnySound));
    DaAi::Comms::hush(*this);
}

void CAI_Stalker::doom()
{
    if (!held() || std::exchange(m_held->grip.doomed, true))
        return;
    if (m_held->grip.cries && m_death_sound_enabled)
        sound().play(StalkerSpace::eStalkerSoundDie);
}

void CAI_Stalker::finish(SHit& blow)
{
    if (held())
        m_held->grip.dies = true;
    Hit(&blow);
}

bool CAI_Stalker::is_blade_in_him(const SHit& hit) const
{
    return held() && m_held->grip.by == hit.whoID && !m_held->grip.dies;
}

void CAI_Stalker::let_go()
{
    if (!held())
        return;
    m_held->leaves = g_hold_times->freed_in;
}

void CAI_Stalker::lose_hold()
{
    m_held.reset();
}

void CAI_Stalker::pose_held()
{
    if (!m_held)
        return;
    // The shell has taken the pose and its layers. Death itself comes a frame before it.
    if (m_pPhysicsShell)
    {
        m_held.reset();
        return;
    }
    HeldBody& body = *m_held;
    IKinematics* const skeleton = smart_cast<IKinematics*>(Visual());
    // The clips are his who holds: they are gone with him.
    if (!Level().Objects.net_Find(body.grip.by))
    {
        body.Leave(skeleton, character_ik_controller());
        lose_hold();
        return;
    }
    const float time = float(Device.dwTimeGlobal - body.grip.began) * 0.001f;
    if (held())
        body.weight = motion::rises(time, 0.f, g_hold_times->taken_in);
    else if ((body.leaves -= client_update_fdelta()) > 0.f)
        body.weight = _min(body.weight, motion::rises(body.leaves, 0.f, g_hold_times->freed_in));
    else
    {
        body.Leave(skeleton, character_ik_controller());
        m_held.reset();
        return;
    }
    body.Show(*skeleton, character_ik_controller(), XFORM(), time);
}
