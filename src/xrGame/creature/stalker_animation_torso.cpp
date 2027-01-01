////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_torso_animation.cpp
//	Created 	: 19.11.2004
//  Modified 	: 19.11.2004
//	Author		: Dmitriy Iassenev
//	Description : Torso animations for monster "Stalker"
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "creature/stalker_animation_manager.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "item/Inventory.h"
#include "item/Weapon.h"
#include "item/Missile.h"
#include "base/object_handler_space.h"
#include "creature/object_handler_planner.h"
#include "creature/stalker_movement_manager_smart_cover.h"
#include "creature/stalker_animation_data.h"
#include "creature/ai/ai_monsters_anims.h"
#include "base/ai_monster_space.h"
#include "object/GameObject.h"
#include "item/HudItem.h"
#include "item/inventory_item.h"
#include "item/InventoryOwner.h"
#include "creature/object_handler.h"
#include "creature/stalker_animation_pair.h"
#include "creature/stalker_animation_state.h"
#include "creature/stalker_movement_manager_base.h"

#include "creature/stalker_animation_manager_impl.h"
#include "xrCore/Tuning.h"

#include <algorithm>

namespace
{
// configs\engine\stalker_gait.ltx
struct ArmsData
{
    u32 looks_back_again; // ms
    float reload_left;    // seconds

    void Read(const Tuning::Section& in)
    {
        in(looks_back_again, "looks_back_again");
        in(reload_left, "reload_left", EPS);
    }
};
const Tuning::Table<ArmsData> g_arms{"engine_stalker_arms"};

// He aims to fire, fires or waits between two bursts.
bool is_firing(const u32 state)
{
    switch (state)
    {
    case ObjectHandlerSpace::eWorldOperatorAim1:
    case ObjectHandlerSpace::eWorldOperatorAim2:
    case ObjectHandlerSpace::eWorldOperatorAimForceFull1:
    case ObjectHandlerSpace::eWorldOperatorAimForceFull2:
    case ObjectHandlerSpace::eWorldOperatorQueueWait1:
    case ObjectHandlerSpace::eWorldOperatorQueueWait2:
    case ObjectHandlerSpace::eWorldOperatorFire1:
    case ObjectHandlerSpace::eWorldOperatorFire2:
    case ObjectHandlerSpace::eWorldOperatorFireNoReload: return true;
    default: return false;
    }
}
} // namespace

MotionID CStalkerAnimationManager::aim_animation(
    const u32& slot, const xr_vector<CAniVector>& animation, const u32& index) const
{
    // The special clips carry the weapon low, about 40 degrees: whoever is about to fire holds it at the shoulder.
    if (!m_special_danger_move || slot != 2 || body_state() != eBodyStateStand ||
        is_firing(object().CObjectHandler::planner().current_action_state_id()))
        return (animation[6].A[index]);

    if (animation[6].A.size() < 7)
    {
		//Alundaio: No need for message as many npcs have special danger move and very few don't
        Msg("! cannot find special danger animations for object with visual %s", object().cNameVisual().c_str());
		//-Alundaio
        return (animation[6].A[index]);
    }

    switch (index)
    {
    case 0: return (animation[6].A[4]);
    case 2: return (animation[6].A[5]);
    case 3: return (animation[6].A[6]);
    default: NODEFAULT;
    }
}

bool CStalkerAnimationManager::weapon_at_shoulder() const
{
    CWeapon* const weapon = smart_cast<CWeapon*>(object().inventory().ActiveItem());
    if (!weapon || strapped(*weapon))
        return false;
    if (weapon->GetState() == CWeapon::eFire || weapon->GetState() == CWeapon::eFire2)
        return true;
    const u32 state = object().CObjectHandler::planner().current_action_state_id();
    return is_firing(state) || state == ObjectHandlerSpace::eWorldOperatorAimingReady1 ||
        state == ObjectHandlerSpace::eWorldOperatorAimingReady2;
}

void CStalkerAnimationManager::torso_play_callback(CBlend* blend)
{
    CAI_Stalker* object = (CAI_Stalker*)blend->CallbackParam;
    VERIFY(object);

    CStalkerAnimationManager& animation = object->animation();
    CStalkerAnimationPair& pair = animation.torso();
    pair.on_animation_end();

    if (animation.m_looking_back)
    {
        animation.m_change_direction_time = Device.dwTimeGlobal + g_arms->looks_back_again;
        animation.m_looking_back = 0;
    }
}

MotionID CStalkerAnimationManager::no_object_animation(const EBodyState& body_state) const
{
    const CAI_Stalker& stalker = object();
    const stalker_movement_manager_smart_cover& movement = stalker.movement();
    const xr_vector<CAniVector>& animation = m_data_storage->m_part_animations.A[body_state].m_torso.A[0].A;

    if (eMentalStateFree == movement.mental_state())
    {
        VERIFY3(eBodyStateStand == movement.body_state(), "Cannot run FREE animations, when body state is not stand!",
            stalker.cName().c_str());

        if (standing())
            return (animation[9].A[1]);

        return (animation[7 + movement.gait_type()].A[1]);
    }

    if (standing())
        return (aim_animation(0, animation, 0));

    if (eMovementTypeWalk == movement.gait_type())
        return (aim_animation(0, animation, 2));

    VERIFY(eMovementTypeRun == movement.gait_type());
    return (aim_animation(0, animation, 3));
}

MotionID CStalkerAnimationManager::unknown_object_animation(u32 slot, const EBodyState& body_state) const
{
    // animation shortcuts
    using STATE = CStalkerAnimationState;
    const xr_vector<STATE>& part_animations = m_data_storage->m_part_animations.A;
    const xr_vector<CAniVector>& animation = part_animations[body_state].m_torso.A[slot].A;
    const xr_vector<CAniVector>& animation_stand = part_animations[eBodyStateStand].m_torso.A[slot].A;

    // stalker shortcuts
    const CAI_Stalker& stalker = object();
    const stalker_movement_manager_smart_cover& movement = stalker.movement();
    const u32 id = stalker.CObjectHandler::planner().current_action_state_id();

    switch (id)
    {
    case ObjectHandlerSpace::eWorldOperatorFire1:
    case ObjectHandlerSpace::eWorldOperatorFire2:
    case ObjectHandlerSpace::eWorldOperatorAim1:
    case ObjectHandlerSpace::eWorldOperatorAim2:
    case ObjectHandlerSpace::eWorldOperatorAimingReady1:
    case ObjectHandlerSpace::eWorldOperatorAimingReady2:
    case ObjectHandlerSpace::eWorldOperatorQueueWait1:
    case ObjectHandlerSpace::eWorldOperatorQueueWait2:
    {
        if (standing())
            return (aim_animation(slot, animation, 0));

        if (eMovementTypeWalk == movement.gait_type())
        {
            if ((body_state == eBodyStateStand) && (slot == 2) && need_look_back())
                return (animation[13 + m_looking_back - 1].A[1]);
            else
                return (aim_animation(slot, animation, 0));
        }

        if ((body_state == eBodyStateStand) && (slot == 2) && need_look_back())
            return (animation[13 + m_looking_back - 1].A[0]);

        VERIFY(eMovementTypeRun == movement.gait_type());
        return (aim_animation(slot, animation, 3));
    }

    case ObjectHandlerSpace::eWorldOperatorStrapping: return (animation_stand[11].A[0]);
    case ObjectHandlerSpace::eWorldOperatorUnstrapping: return (animation_stand[12].A[0]);
    case ObjectHandlerSpace::eWorldOperatorStrapping2Idle: return (animation_stand[11].A[1]);
    case ObjectHandlerSpace::eWorldOperatorUnstrapping2Idle: return (animation_stand[12].A[1]);
    }

    if (eMentalStateFree == movement.mental_state())
    {
        VERIFY3(eBodyStateStand == movement.body_state(), "Cannot run FREE animation when body state is not stand!",
            object().cName().c_str());

        if (standing())
            return (animation[9].A[1]);

        return (animation[7 + movement.gait_type()].A[1]);
    }

    if (standing())
        return (aim_animation(slot, animation, 0));

    if (eMovementTypeWalk == movement.gait_type())
        return (aim_animation(slot, animation, 2));

    VERIFY(eMovementTypeRun == movement.gait_type());

    if (eBodyStateStand == movement.body_state())
        return (aim_animation(slot, animation, 3));

    return (aim_animation(slot, animation, 3));
}

// The body reloads as long as its weapon does, whose state goes by the clip of the first person.
void CStalkerAnimationManager::pace_reload()
{
    const BlendRef& chest = torso().blend();
    CWeapon* const weapon = smart_cast<CWeapon*>(object().inventory().ActiveItem());
    if (!chest || !chest->stop_at_end || !weapon || weapon->GetState() != CWeapon::eReload)
        return;
    const auto& clips = m_data_storage->m_part_animations.A[body_state()].m_torso.A[weapon->animation_slot()].A[4].A;
    if (std::ranges::find(clips, chest->motionID) == clips.end())
        return;
    const float left = float(weapon->StateLeft()) / 1000.f;
    const float to_go = chest->timeTotal - (SAMPLE_SPF + EPS) - chest->timeCurrent;
    if (left < g_arms->reload_left || to_go <= 0.f)
        return;
    const float authored = m_skeleton_animated->LL_GetMotionDef(chest->motionID)->Speed();
    chest->speed = clampr(to_go / left, authored * gait::g_pace->least_rate, authored * gait::g_pace->most_rate);
}

MotionID CStalkerAnimationManager::weapon_animation(CWeapon& weapon, const EBodyState& body_state)
{
    const u32 slot = weapon.animation_slot();
    const xr_vector<CAniVector>& animation = m_data_storage->m_part_animations.A[body_state].m_torso.A[slot].A;

    switch (weapon.GetState())
    {
    case CWeapon::eReload:
    {
        switch (weapon.GetReloadState())
        {
        case CWeapon::eSubstateReloadInProcess: return (animation[4].A[1]);
        case CWeapon::eSubstateReloadEnd: return (animation[4].A[2]);
        default: return (animation[4].A[0]);
        }
    }
    case CWeapon::eShowing: return (torso().select(animation[0].A));
    case CWeapon::eHiding: return (torso().select(animation[3].A));
    case CWeapon::eHidden: return (no_object_animation(body_state));
    case CWeapon::eFire:
    case CWeapon::eFire2:
    {
        CAI_Stalker& stalker = object();
        stalker_movement_manager_smart_cover& movement = stalker.movement();
        if (standing())
            return (animation[1].A[0]);

        if (eMovementTypeWalk == movement.gait_type())
        {
            if ((body_state == eBodyStateStand) && (slot == 2) && need_look_back())
                return (animation[13 + m_looking_back - 1].A[1 /**1**/]);
            else
                return (animation[1].A[0 /**2**/]);
        }

        if ((body_state == eBodyStateStand) && (slot == 2) && need_look_back())
            return (animation[13 + m_looking_back - 1].A[0]);

        VERIFY(eMovementTypeRun == movement.gait_type());
        return (animation[1].A[3]);
    }
    }

    return (unknown_object_animation(slot, body_state));
}

MotionID CStalkerAnimationManager::missile_animation(CMissile& missile, const EBodyState& body_state)
{
    const u32 slot = missile.animation_slot();
    const xr_vector<CAniVector>& animation = m_data_storage->m_part_animations.A[body_state].m_torso.A[slot].A;
    //	const xr_vector<CAniVector>		&animation =
    // m_data_storage->m_part_animations.A[eBodyStateStand].m_torso.A[slot].A;

    switch (missile.GetState())
    {
    case CMissile::eShowing: {
        return (torso().select(animation[0].A));
    }
    case CMissile::eHiding: {
        return (torso().select(animation[3].A));
    }
    case CMissile::eThrowStart:
    {
        return (animation[1].A[0]);
    }
    case CMissile::eReady:
    {
        return (animation[1].A[1]);
    }
    case CMissile::eThrow:
    {
        return (animation[1].A[2]);
    }
    case CMissile::eThrowEnd: {
        return (animation[6].A[0]);
    }
    case CMissile::eBore: {
        return (animation[1].A[1]);
    }
    case CMissile::eHidden: {
        return (animation[6].A[0]);
    }
    case CMissile::eIdle:
    default:
    {
        CAI_Stalker& stalker = object();
        stalker_movement_manager_smart_cover& movement = stalker.movement();
        if (standing())
        {
            return (animation[6].A[0]);
        }

        if (eMovementTypeWalk == movement.gait_type())
        {
            return (animation[6].A[2]);
        }

        return (animation[6].A[3]);
    }
    }
}

MotionID CStalkerAnimationManager::assign_torso_animation()
{
    EBodyState body_state = this->body_state();

    CInventoryItem* item = object().inventory().ActiveItem();
    if (!item)
        return (no_object_animation(body_state));

    if (CWeapon* weapon = smart_cast<CWeapon*>(item))
    {
        if (!strapped(*weapon))
            return (weapon_animation(*weapon, body_state));

        return (no_object_animation(body_state));
    }

    if (CMissile* missile = smart_cast<CMissile*>(item))
        return (missile_animation(*missile, body_state));

    return (unknown_object_animation(0, body_state));
}
