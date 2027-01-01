////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_animation_bones.cpp
//	Created 	: 25.02.2003
//  Modified 	: 19.11.2004
//	Author		: Dmitriy Iassenev
//	Description : Stalker animation manager : bones the sight turns
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "creature/stalker_animation_manager.h"
#include "creature/stalker_bones.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "creature/sight_manager.h"
#include "creature/stalker_movement_manager_smart_cover.h"
#include "player/EffectorShot.h"
#include "object/GameObject.h"
#include "base/section_defs.h"
#include "creature/stalker_animation_pair.h"
#include "creature/stalker_movement_manager_base.h"
#include "creature/stalker_movement_params.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\stalker_gait.ltx
struct BonesData
{
    float recoil; // of the recoil of the camera

    void Read(const Tuning::Section& in) { in(recoil, "recoil"); }
};
const Tuning::Table<BonesData> g_bones{"engine_stalker_bones"};
} // namespace

void CStalkerAnimationManager::declare_bone_turns()
{
    IKinematics* kinematics = smart_cast<IKinematics*>(m_visual);
    VERIFY(kinematics);

    const StalkerBones& bones = def_of<StalkerBones>(object().cNameSect());
    constexpr pcstr keys[] = {"bone_spin", "bone_shoulder", "bone_head"};
    static_assert(std::size(keys) == std::size(decltype(m_bone_turns){}));
    for (size_t i = 0; i < std::size(keys); ++i)
    {
        kinematics->RemoveLayer(m_bone_turns[i]);
        m_bone_turns[i] = kinematics->AddLayer(
            {.bone = kinematics->LL_BoneID(bones.turned[i]), .kind = poses::LayerKind::ModelTurn});
        if (m_bone_turns[i])
            continue;

        static u32 hits = 0;
        ++hits;
        if (hits <= 10 || (hits % 500) == 0)
            Msg("! %s: bone '%s' (%s) is not in the model, rotation not assigned (case %u)",
                object().cNameSect().c_str(), bones.turned[i].c_str(), keys[i], hits);
    }
    weigh_bone_turns(poses::LayerWeight::Constant);
}

void CStalkerAnimationManager::weigh_bone_turns(poses::LayerWeight weigh_by)
{
    m_bone_turns_weigh_by = weigh_by;
    renew_bone_turns();
}

void CStalkerAnimationManager::renew_bone_turns()
{
    IKinematics* kinematics = smart_cast<IKinematics*>(m_visual);
    VERIFY(kinematics);

    const CSightManager& sight = object().sight();
    Fmatrix turns[] = {
        sight.current_spine_rotation(), sight.current_shoulder_rotation(), sight.current_head_rotation()};

    // On the way into a pose of a cover and out of it the turns follow the motion, else the sight and the shots of the
    // weapon in the hands.
    if (m_bone_turns_weigh_by == poses::LayerWeight::Constant)
    {
        CWeaponShotEffector& effector = object().weapon_shot_effector();
        if (!sight.enabled())
            std::fill(std::begin(turns), std::end(turns), Fidentity);
        else if (effector.IsActive())
        {
            Fvector angles;
            effector.GetDeltaAngle(angles);
            angles.x = angle_normalize_signed(angles.x);
            angles.y = angle_normalize_signed(angles.y);
            angles.z = angle_normalize_signed(angles.z);
            angles.mul(object().movement().current_params().cover() ? 0.f : g_bones->recoil);

            Fmatrix recoil;
            recoil.setXYZ(angles);
            for (Fmatrix& turn : turns)
                turn.mulA_43(recoil);
        }
        if (sight.glancing())
            sight.add_glance(turns);
    }

    if (const float hold = object().weight_of_hold(); hold > 0.f)
    {
        for (Fmatrix& turn : turns)
            poses::blend(turn, Fidentity, hold);
    }

    for (size_t i = 0; i < std::size(turns); ++i)
    {
        kinematics->SetLayer(m_bone_turns[i], turns[i]);
        kinematics->WeighLayer(m_bone_turns[i], m_bone_turns_weigh_by, global().blend());
    }
}

void CStalkerAnimationManager::settle_bone_turns()
{
    if (m_bone_turns_weigh_by != poses::LayerWeight::Constant)
        weigh_bone_turns(poses::LayerWeight::Constant);
}
