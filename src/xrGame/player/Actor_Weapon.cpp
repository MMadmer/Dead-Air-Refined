// Actor_Weapon.cpp:	 для работы с оружием
//////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "item/da_gamepad_feedback.h"

#include "player/Actor.h"
#include "item/Inventory.h"
#include "item/Weapon.h"
#include "level/map_manager.h"
#include "object/Level.h"
#include "object/CharacterPhysicsSupport.h"
#include "player/EffectorShot.h"
#include "item/player_hud.h"
#include "item/WeaponMagazined.h"
#include "base/actor_defs.h"
#include "item/CameraEffector.h"
#include "base/combat/CameraRecoil.h"
#include "base/combat/WeaponMount.h"
#include "base/combat/WeaponStats.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "base/game_event.h"
#include "object/GameObject.h"
#include "item/inventory_item.h"
#include "item/InventoryOwner.h"
#include "object/PHMovementControl.h"
#include "item/HandsDirector.h"
#include "item/HandsHold.h"
#include "player/PlayerMovement.h"
#include "object/Interaction.h"
#include "object/ShootingObject.h"
#include "item/WeaponAmmo.h"
#include "xrEngine/IGame_Level.h"
#include "base/inventory_space.h"
#include "base/xrMessages.h"

static const float VEL_MAX = 10.f;
static const float VEL_A_MAX = 10.f;

#define GetWeaponParam(pWeapon, func_name, def_value) ((pWeapon) ? (pWeapon->func_name) : def_value)

//возвращает текуший разброс стрельбы (в радианах)с учетом движения
namespace
{
// A lamp, a lighter or a detector in the left hand leaves the weapon to one hand (the item stays in the hand while
// aiming, CCustomDetector::UpdateVisibility). Without the support hand the hold sways more - a two-handed grip lowers
// the vertical and lateral tremor of aiming and shoots measurably tighter (Kelleran, ODU 2018), shooters report
// groups about half the size - and the loose wrist lets the gun rotate further and come back slower after each shot
// (high-speed footage: much more rotation, most of it after the bullet is out).
constexpr float kOneHandDispersion = 1.6f;
constexpr float kOneHandRecoil = 1.5f;
constexpr float kOneHandRelax = 0.75f;

bool left_hand_busy() { return g_player_hud && g_player_hud->attached_item(1); }
} // namespace

float CActor::GetWeaponAccuracy() const
{
    CWeapon* W = smart_cast<CWeapon*>(inventory().ActiveItem());
    const float hand_k = left_hand_busy() ? kOneHandDispersion : 1.f;

    if (IsZoomAimingMode() && W && !GetWeaponParam(W, IsRotatingToZoom(), false))
    {
        return m_fDispAim * hand_k;
    }
    float dispersion = m_fDispBase * GetWeaponParam(W, Get_PDM_Base(), 1.0f);

    CEntity::SEntityState state;
    if (g_State(state))
    {
        // fAVelocity = angle velocity
        dispersion *=
            (1.0f + (state.fAVelocity / VEL_A_MAX) * m_fDispVelFactor * GetWeaponParam(W, Get_PDM_Vel_F(), 1.0f));
        // fVelocity = linear velocity
        dispersion *=
            (1.0f + (state.fVelocity / VEL_MAX) * m_fDispVelFactor * GetWeaponParam(W, Get_PDM_Vel_F(), 1.0f));

        bool bAccelerated = isActorAccelerated(MovingState(), IsZoomAimingMode());
        if (bAccelerated || !state.bCrouch)
        {
            dispersion *= (1.0f + m_fDispAccelFactor * GetWeaponParam(W, Get_PDM_Accel_F(), 1.0f));
        }

        if (state.bCrouch)
        {
            dispersion *= (1.0f + m_fDispCrouchFactor * GetWeaponParam(W, Get_PDM_Crouch(), 1.0f));
            if (!bAccelerated)
            {
                dispersion *= (1.0f + m_fDispCrouchNoAccelFactor * GetWeaponParam(W, Get_PDM_Crouch_NA(), 1.0f));
            }
        }
    }
    return dispersion * hand_k;
}

combat::Line CActor::line_of_fire(const Fvector& reach)
{
    // A left hand throws from the left.
    Fvector offset = reach;
    if (g_hud_mirror < 0.f && HUDview())
        offset.x = -offset.x;
    XFORM().transform_dir(offset);
    return {offset.add(Cameras().Position()), Cameras().Direction()};
}

bool CActor::may_fire() const { return inventory().ActiveItem(); }

void CActor::g_WeaponBones(int& L, int& R1, int& R2)
{
    R1 = m_r_hand;
    R2 = m_r_finger2;
    L = m_l_finger1;
}

BOOL CActor::g_State(SEntityState& state) const
{
    const u32 moving = MovingState();
    state.bJump = !!(moving & mcJump);
    state.bCrouch = !!(moving & mcCrouch);
    state.bFall = !!(moving & mcFall);
    state.bSprint = !!(moving & mcSprint);
    state.fVelocity = character_physics_support()->movement()->GetVelocityActual();
    state.fAVelocity = fCurAVelocity;
    return TRUE;
}

void CActor::SetCantRunState(bool bDisable)
{
    if (g_Alive() && this == Level().CurrentEntity())
    {
        Level().Post({ GEG_PLAYER_DISABLE_SPRINT, ID(), GameEvent::SprintBlock{ s8(bDisable ? 1 : -1) } });
    };
}

// Before him, where he looks: lower when he looks down or crouches.
bool CActor::ObjectHands(Fvector& at, float& reach)
{
    constexpr float ahead = 0.65f, lowered = 0.35f, of_height = 0.6f;
    // From the hands to the middle of what they take, which lies deeper than the look has met it.
    constexpr float to_middle = 0.4f;
    Fvector look = LookCamera().pose.forward();
    const float up = look.y;
    look.y = 0.f;
    look.normalize_safe();
    at.mul(look, ahead);
    at.y = CameraHeight() * of_height + up * lowered;
    reach = Interaction::arm_reach + to_middle;
    return true;
}

// Something is dragged along with the hands.
void CActor::HideAllWeapons(bool hide)
{
    if (hide)
        m_load_hands.take({.owner = hands::Owner::Load, .hands = hands::None});
    else
        m_load_hands.give_back();
}
static constexpr u16 BestWeaponSlots[]{INV_SLOT_3, INV_SLOT_2, GRENADE_SLOT, KNIFE_SLOT};

#define ENEMY_HIT_SPOT "mp_hit_sector_location"
BOOL g_bShowHitSectors = TRUE;

void CActor::HitSector(IGameObject* who, IGameObject* weapon)
{
    if (!g_bShowHitSectors)
        return;
    if (!g_Alive())
        return;

    bool bShowHitSector = true;

    CEntityAlive* pEntityAlive = smart_cast<CEntityAlive*>(who);

    if (!pEntityAlive || this == who)
        bShowHitSector = false;

    if (weapon)
    {
        CWeapon* pWeapon = smart_cast<CWeapon*>(weapon);
        if (pWeapon)
        {
            if (pWeapon->IsSilencerAttached())
            {
                bShowHitSector = false;
            }
        }
    }

    if (!bShowHitSector)
        return;
    Level().MapManager().AddMapLocation(ENEMY_HIT_SPOT, who->ID());
}

void CActor::on_weapon_shot_start(CWeapon* weapon)
{
    CameraRecoil camera_recoil(IsZoomAimingMode() ? weapon->Stats().aimed_recoil : weapon->Stats().recoil);
    const bool one_hand = left_hand_busy();
    if (one_hand)
    {
        camera_recoil.Dispersion *= kOneHandRecoil;
        camera_recoil.DispersionInc *= kOneHandRecoil;
        camera_recoil.MaxAngleVert *= kOneHandRecoil;
        camera_recoil.MaxAngleHorz *= kOneHandRecoil;
        camera_recoil.StepAngleHorz *= kOneHandRecoil;
        camera_recoil.RelaxSpeed *= kOneHandRelax;
    }

    CCameraShotEffector* effector = smart_cast<CCameraShotEffector*>(Cameras().GetCamEffector(eCEShot));
    if (!effector)
    {
        effector = (CCameraShotEffector*)Cameras().AddCamEffector(xr_new<CCameraShotEffector>(camera_recoil));
    }
    else if (effector->m_WeaponID != weapon->ID() || m_shot_one_hand != one_hand)
    {
        effector->Initialize(camera_recoil);
    }
    m_shot_one_hand = one_hand;

    effector->m_WeaponID = weapon->ID();
    R_ASSERT(effector);

    effector->SetRndSeed(GetShotRndSeed());
    effector->SetActor(this);
    effector->Shot(weapon);
    GamepadFeel::Shot(*weapon);
}

void CActor::on_weapon_shot_update()
{
    CCameraShotEffector* effector = smart_cast<CCameraShotEffector*>(Cameras().GetCamEffector(eCEShot));
    if (effector)
    {
        update_camera(effector);
    }
}

void CActor::on_weapon_shot_remove(CWeapon* weapon) { Cameras().RemoveCamEffector(eCEShot); }
void CActor::on_weapon_shot_stop()
{
    CCameraShotEffector* effector = smart_cast<CCameraShotEffector*>(Cameras().GetCamEffector(eCEShot));
    if (effector && effector->IsActive())
    {
        effector->StopShoting();
    }
}

void CActor::on_weapon_hide(CWeapon* weapon)
{
    CCameraShotEffector* effector = smart_cast<CCameraShotEffector*>(Cameras().GetCamEffector(eCEShot));
    if (effector && effector->IsActive())
        effector->Reset();
}

Fvector CActor::weapon_recoil_delta_angle()
{
    CCameraShotEffector* effector = smart_cast<CCameraShotEffector*>(Cameras().GetCamEffector(eCEShot));
    Fvector result = {0.f, 0.f, 0.f};

    if (effector)
        effector->GetDeltaAngle(result);

    return (result);
}

Fvector CActor::weapon_recoil_last_delta()
{
    CCameraShotEffector* effector = smart_cast<CCameraShotEffector*>(Cameras().GetCamEffector(eCEShot));
    Fvector result = {0.f, 0.f, 0.f};

    if (effector)
        effector->GetLastDelta(result);

    return (result);
}
//////////////////////////////////////////////////////////////////////////

void CActor::SpawnAmmoForWeapon(CInventoryItem* pIItem)
{
    if (!pIItem)
        return;

    CWeaponMagazined* pWM = smart_cast<CWeaponMagazined*>(pIItem);
    if (!pWM || !pWM->AutoSpawnAmmo())
        return;

    ///	CWeaponAmmo* pAmmo = smart_cast<CWeaponAmmo*>(inventory().GetAny( (pWM->m_ammoTypes[0].c_str()) ));
    //	if (!pAmmo)
    pWM->SpawnAmmo(0xffffffff, nullptr, ID());
};

void CActor::RemoveAmmoForWeapon(CInventoryItem* pIItem)
{
    if (!pIItem)
        return;

    CWeaponMagazined* pWM = smart_cast<CWeaponMagazined*>(pIItem);
    if (!pWM || !pWM->AutoSpawnAmmo())
        return;

    CWeaponAmmo* pAmmo = smart_cast<CWeaponAmmo*>(inventory().GetAny(pWM->m_ammoTypes[0]));
    if (!pAmmo)
        return;
    //--- мы нашли патроны к текущему оружию
    pAmmo->DestroyObject();
};
