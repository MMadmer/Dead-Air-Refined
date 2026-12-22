#include "StdAfx.h"

#include "Actor.h"
#include "Inventory.h"
#include "Weapon.h"
#include "xrEngine/CameraBase.h"
#include "xrMessages.h"
#include "ActorBackpack.h"

#include "Level.h"
#include "UIGameCustom.h"
#include "ActorCondition.h"
#include "game_cl_base.h"
#include "WeaponMagazined.h"
#include "CustomOutfit.h"
#include "CharacterPhysicsSupport.h"
#include "ActorEffector.h"
#include "static_cast_checked.hpp"
#include "player_hud.h"
#include "PHMovementControl.h"
#include "da_water_actor.h"

#ifdef DEBUG
#include "PHDebug.h"
#endif
static const float s_fLandingTime1 = 0.1f; // через сколько снять флаг Landing1 (т.е. включить следующую анимацию)
static const float s_fLandingTime2 = 0.3f; // через сколько снять флаг Landing2 (т.е. включить следующую анимацию)
static const float s_fJumpTime = 0.3f;
static const float s_fJumpGroundTime = 0.1f; // для снятия флажка Jump если на земле
const float s_fFallTime = 0.2f;

IC static void generate_orthonormal_basis1(const Fvector& dir, Fvector& updir, Fvector& right)
{
    right.crossproduct(dir, updir); //. <->
    right.normalize();
    updir.crossproduct(right, dir);
}

void CActor::g_cl_ValidateMState(float dt, u32 mstate_wf)
{
    // The validation runs on the player's keys, and a key set without crouch stands the body
    // back up every frame - which is why the roll's crouch never held. Mid-roll the wish is
    // the roll's: crouched, no jump, no sprint. The stand-up at the end goes through the same
    // box switch and camera lerp a released crouch key does.
    if (m_fall_roll.active)
        mstate_wf = (mstate_wf & ~(mcJump | mcSprint)) | mcCrouch;
    // Lookout
    if ((mstate_wf & mcLLookout) && (mstate_wf & mcRLookout))
    {
        // It's impossible to perform right and left lookouts in the same time
        mstate_real &= ~mcLookout;
    }
    else if (mstate_wf & mcLookout)
    {
        // Activate one of lookouts
        mstate_real |= mstate_wf & mcLookout;
    }
    else
    {
        // No lookouts needed
        mstate_real &= ~mcLookout;
    }

    if (mstate_real & (mcJump | mcFall | mcLanding | mcLanding2))
        mstate_real &= ~mcLookout;

    // закончить приземление
    if (mstate_real & (mcLanding | mcLanding2))
    {
        m_fLandingTime -= dt;
        if (m_fLandingTime <= 0.f)
        {
            mstate_real &= ~(mcLanding | mcLanding2);
            mstate_real &= ~(mcFall | mcJump);
        }
    }
    // закончить падение
    if (character_physics_support()->movement()->gcontact_Was)
    {
        if (mstate_real & mcFall)
        {
            if (character_physics_support()->movement()->GetContactSpeed() > 4.f)
            {
                if (fis_zero(character_physics_support()->movement()->gcontact_HealthLost))
                {
                    m_fLandingTime = s_fLandingTime1;
                    mstate_real |= mcLanding;
                    callback(GameObject::eActorLand1)(lua_game_object());
                }
                else
                {
                    m_fLandingTime = s_fLandingTime2;
                    mstate_real |= mcLanding2;
                    callback(GameObject::eActorLand2)(lua_game_object());
                }
            }
        }
        m_bJumpKeyPressed = TRUE;
        m_fJumpTime = s_fJumpTime;
        mstate_real &= ~(mcFall | mcJump);
    }
    if ((mstate_wf & mcJump) == 0)
        m_bJumpKeyPressed = FALSE;

    // Зажало-ли меня/уперся - не двигаюсь
    if (((character_physics_support()->movement()->GetVelocityActual() < 0.2f) &&
            (!(mstate_real & (mcFall | mcJump)))) ||
        character_physics_support()->movement()->bSleep)
    {
        mstate_real &= ~mcAnyMove;
    }
    if (character_physics_support()->movement()->Environment() == CPHMovementControl::peOnGround ||
        character_physics_support()->movement()->Environment() == CPHMovementControl::peAtWall)
    {
        // если на земле гарантированно снимать флажок Jump
        if (((s_fJumpTime - m_fJumpTime) > s_fJumpGroundTime) && (mstate_real & mcJump))
        {
            mstate_real &= ~mcJump;
            m_fJumpTime = s_fJumpTime;
        }
    }
    if (character_physics_support()->movement()->Environment() == CPHMovementControl::peAtWall)
    {
        if (!(mstate_real & mcClimb))
        {
            mstate_real |= mcClimb;
            mstate_real &= ~mcSprint;
            cam_SetLadder();
        }
    }
    else
    {
        if (mstate_real & mcClimb)
        {
            cam_UnsetLadder();
        }
        mstate_real &= ~mcClimb;
    };

    if (mstate_wf != mstate_real)
    {
        if ((mstate_real & mcCrouch) && ((0 == (mstate_wf & mcCrouch)) || mstate_real & mcClimb))
        {
            if (character_physics_support()->movement()->ActivateBoxDynamic(0))
            {
                mstate_real &= ~mcCrouch;
            }
        }
    }

    if (!CanAccelerate() && isActorAccelerated(mstate_real, IsZoomAimingMode()))
    {
        mstate_real ^= mcAccel;
    };

    if (this == Level().CurrentControlEntity())
    {
        bool bOnClimbNow = !!(mstate_real & mcClimb);
        bool bOnClimbOld = !!(mstate_old & mcClimb);

        if (bOnClimbNow != bOnClimbOld)
        {
            SetWeaponHideState(INV_STATE_LADDER, bOnClimbNow);
        };
    };
};

void CActor::g_cl_CheckControls(u32 mstate_wf, Fvector& vControlAccel, float& Jump, float dt)
{
    float cam_eff_factor = 0.0f;
    mstate_old = mstate_real;
    vControlAccel.set(0, 0, 0);

    // A rolling player is crouched and moving forward and wants nothing else; the keys still
    // land in mstate_wishful and take over the moment the roll ends.
    UpdateFallRoll(dt);
    if (m_fall_roll.active)
        mstate_wf = mcCrouch | mcFwd;

    if (!(mstate_real & mcFall) &&
        (character_physics_support()->movement()->Environment() == CPHMovementControl::peInAir))
    {
        m_fFallTime -= dt;
        if (m_fFallTime <= 0.f)
        {
            m_fFallTime = s_fFallTime;
            mstate_real |= mcFall;
            mstate_real &= ~mcJump;
        }
    }

    // Wading. The depth comes from the movement control, which took it off the baked water
    // field this frame; mcWade is a report, not a wish, so it is written straight into
    // mstate_real and never masked out of mstate_wishful below.
    const SDaWaterActorCfg& wcfg = da_water_actor_cfg();
    const float water_depth = character_physics_support()->movement()->WaterDepth();
    if (water_depth > wcfg.ankle)
        mstate_real |= mcWade;
    else
        mstate_real &= ~mcWade;

    if (!CanMove())
    {
        if (mstate_wf & mcAnyMove)
        {
            StopAnyMove();
            mstate_wf &= ~mcAnyMove;
            mstate_wf &= ~mcJump;
        }
    }
    // update player accel
    if (mstate_wf & mcFwd)
        vControlAccel.z += 1;
    if (mstate_wf & mcBack)
        vControlAccel.z += -1;
    if (mstate_wf & mcLStrafe)
        vControlAccel.x += -1;
    if (mstate_wf & mcRStrafe)
        vControlAccel.x += 1;

    CPHMovementControl::EEnvironment curr_env = character_physics_support()->movement()->Environment();
    if (curr_env == CPHMovementControl::peOnGround || curr_env == CPHMovementControl::peAtWall)
    {
        // crouch
        if ((0 == (mstate_real & mcCrouch)) && (mstate_wf & mcCrouch))
        {
            if (mstate_real & mcClimb)
            {
                mstate_wf &= ~mcCrouch;
            }
            else
            {
                character_physics_support()->movement()->EnableCharacter();
                bool Crouched = false;
                if (isActorAccelerated(mstate_wf, IsZoomAimingMode()))
                    Crouched = character_physics_support()->movement()->ActivateBoxDynamic(1);
                else
                    Crouched = character_physics_support()->movement()->ActivateBoxDynamic(2);

                if (Crouched)
                    mstate_real |= mcCrouch;
            }
        }
        // jump
        m_fJumpTime -= dt;

        if (CanJump() && (mstate_wf & mcJump))
        {
            CBackpack* backpack = GetBackpack();
            if (backpack)
                m_fJumpSpeed *= backpack->m_fJumpSpeed;

            mstate_real |= mcJump;
            m_bJumpKeyPressed = TRUE;
            Jump = m_fJumpSpeed;
            m_fJumpTime = s_fJumpTime;

            //уменьшить силу игрока из-за выполненого прыжка
            if (!GodMode())
                conditions().ConditionJump(inventory().TotalWeight() / MaxCarryWeight());
        }

        // mask input into "real" state
        u32 move = mcAnyMove | mcAccel;

        if (mstate_real & mcCrouch)
        {
            if (!isActorAccelerated(mstate_real, IsZoomAimingMode()) &&
                isActorAccelerated(mstate_wf, IsZoomAimingMode()))
            {
                character_physics_support()->movement()->EnableCharacter();
                if (!character_physics_support()->movement()->ActivateBoxDynamic(1))
                    move &= ~mcAccel;
            }

            if (isActorAccelerated(mstate_real, IsZoomAimingMode()) &&
                !isActorAccelerated(mstate_wf, IsZoomAimingMode()))
            {
                character_physics_support()->movement()->EnableCharacter();
                if (character_physics_support()->movement()->ActivateBoxDynamic(2))
                    mstate_real &= ~mcAccel;
            }
        }

        if ((mstate_wf & mcSprint) && !CanSprint())
            mstate_wf &= ~mcSprint;

        mstate_real &= (~move);
        mstate_real |= (mstate_wf & move);

        if (mstate_wf & mcSprint)
            mstate_real |= mcSprint;
        else
            mstate_real &= ~mcSprint;
        if (!(mstate_real & (mcFwd | mcLStrafe | mcRStrafe)) || mstate_real & (mcCrouch | mcClimb) ||
            !isActorAccelerated(mstate_wf, IsZoomAimingMode()))
        {
            mstate_real &= ~mcSprint;
            mstate_wishful &= ~mcSprint;
        }

        // check player move state
        if (mstate_real & mcAnyMove)
        {
            BOOL bAccelerated = isActorAccelerated(mstate_real, IsZoomAimingMode()) && CanAccelerate();

            // correct "mstate_real" if opposite keys pressed
            if (_abs(vControlAccel.z) < EPS)
                mstate_real &= ~(mcFwd + mcBack + mcSprint);
            if (_abs(vControlAccel.x) < EPS)
                mstate_real &= ~(mcLStrafe + mcRStrafe);

            // normalize and analyze crouch and run
            float scale = vControlAccel.magnitude();
            if (scale > EPS)
            {
                scale = m_fWalkAccel / scale;

                const MovementTuning tuning = GetMovementTuning();
                const float maxWalkWeight = MaxWalkWeight();
                float overweight =
                    (inventory().TotalWeight() - maxWalkWeight) * (maxWalkWeight * tuning.overweight_rate);
                clamp(overweight, 0.0f, tuning.overweight_cap);

                float movementFactor = 1.0f;
                if (mstate_real & mcSprint)
                {
                    const PIItem activeItem = inventory().ActiveItem();
                    const float activeItemWeight = activeItem ? activeItem->Weight() : 0.f;
                    float weaponWeight = 0.0f;
                    const auto activeWeapon = smart_cast<const CWeaponMagazined*>(activeItem);
                    if (activeWeapon)
                        weaponWeight = activeWeapon->Weight();

                    const CCustomOutfit* outfit = GetOutfit();
                    const float outfitWeight = outfit ? outfit->Weight() : 0.f;
                    const float runFactor = std::lerp(mstate_real & mcBack ? m_fRunBackFactor : m_fRunFactor,
                        tuning.overweight_speed_floor, overweight);
                    movementFactor =
                        SprintMovementFactor(activeItemWeight, weaponWeight, outfitWeight, runFactor);
                }
                else if (bAccelerated)
                {
                    movementFactor = mstate_real & mcBack ? m_fRunBackFactor : m_fRunFactor;
                    movementFactor = std::lerp(movementFactor, tuning.overweight_speed_floor, overweight);
                }
                else
                {
                    if (mstate_real & mcBack)
                        movementFactor = m_fWalkBackFactor;
                    else if (mstate_real & (mcLStrafe | mcRStrafe) && !(mstate_real & mcCrouch))
                        movementFactor = m_fWalk_StrafeFactor;
                    movementFactor *= std::lerp(1.0f, tuning.overweight_speed_floor, overweight);
                }

                scale *= movementFactor;

                if (mstate_real & mcCrouch)
                    scale *= m_fCrouchFactor;
                if (mstate_real & mcClimb)
                    scale *= m_fClimbFactor;

                // Drag rises with the column you are pushing through: linear from the ankle to
                // wade_full, flat past it. Deep water is meant to be slow, not a wall - the
                // barrier is the level geometry, and this must not become a second one.
                if (mstate_real & mcWade)
                {
                    const float wade =
                        clampr((water_depth - wcfg.ankle) / _max(wcfg.wade_full - wcfg.ankle, EPS_S), 0.f, 1.f);
                    scale *= 1.f - (1.f - wcfg.wade_speed_min) * wade;
                }

                CBackpack* backpack = GetBackpack();
                if (backpack)
                {
                    scale *= backpack->m_fWalkAccel;
                    if (inventory().TotalWeight() > MaxCarryWeight())
                        scale *= backpack->m_fOverweightWalkK;
                }

                vControlAccel.mul(scale);
                cam_eff_factor = scale;
            } // scale>EPS
        } //(mstate_real&mcAnyMove)
    } // peOnGround || peAtWall

    if (IsGameTypeSingle() && cam_eff_factor > EPS)
    {
        pcstr stateAnimation{};

        // Effector names are part of the content contract: the original engine asks for
        // sprint/move_fwd/move_back and the shipped anim set has none of them, so only the
        // two strafe effectors ever play. Renaming them to the files that do exist
        // (go_front/go_back) revived a camera and HUD lurch on every forward/back step.
        if (mstate_real & mcSprint && !(mstate_old & mcSprint))
            stateAnimation = "sprint";
        else if (mstate_real & mcLStrafe && !(mstate_old & mcLStrafe))
            stateAnimation = "strafe_left";
        else if (mstate_real & mcRStrafe && !(mstate_old & mcRStrafe))
            stateAnimation = "strafe_right";
        else if (mstate_real & mcFwd && !(mstate_old & mcFwd))
            stateAnimation = "move_fwd";
        else if (mstate_real & mcBack && !(mstate_old & mcBack))
            stateAnimation = "move_back";

        if (stateAnimation)
        { // play moving cam effect
            auto* control_entity = smart_cast<CActor*>(Level().CurrentControlEntity());
            R_ASSERT2(control_entity, "current control entity is NULL");
            CEffectorCam* ec = control_entity->Cameras().GetCamEffector(eCEActorMoving);
            if (!ec)
            {
                string_path eff_name;
                xr_sprintf(eff_name, sizeof(eff_name), "%s.anm", stateAnimation);
                string_path ce_path;
                string_path anm_name;
                strconcat(sizeof(anm_name), anm_name, "camera_effects" DELIMITER "actor_move" DELIMITER, eff_name);
                if (FS.exist(ce_path, "$game_anims$", anm_name))
                {
                    CAnimatorCamLerpEffectorConst* e = xr_new<CAnimatorCamLerpEffectorConst>();
                    float max_scale = 70.0f;
                    float factor = cam_eff_factor / max_scale;
                    e->SetFactor(factor);
                    e->SetType(eCEActorMoving);
                    e->SetHudAffect(false);
                    e->SetCyclic(false);
                    e->Start(anm_name);
                    control_entity->Cameras().AddCamEffector(e);
                }
            }
        }
    }
    if (m_fall_roll.active)
    {
        // The state reads as a forward crouch walk for the animations; the speed itself is
        // set in g_Physics, past the hit slow-down and the stamina checks that scale this
        // vector.
        mstate_real |= mcFwd;
        mstate_real &= ~(mcSprint | mcBack | mcLStrafe | mcRStrafe | mcLookout);
    }

    // transform local dir to world dir
    Fmatrix mOrient;
    mOrient.rotateY(-r_model_yaw);
    mOrient.transform_dir(vControlAccel);
}

#define ACTOR_ANIM_SECT "actor_animation"

#define ACTOR_LLOOKOUT_ANGLE PI_DIV_4
#define ACTOR_RLOOKOUT_ANGLE PI_DIV_4

void CActor::g_Orientate(u32 mstate_rl, float dt)
{
    static float l_strafe_yaw = deg2rad(pSettings->r_float(ACTOR_ANIM_SECT, "l_strafe_yaw"));
    static float r_strafe_yaw = deg2rad(pSettings->r_float(ACTOR_ANIM_SECT, "r_strafe_yaw"));

    if (!g_Alive())
        return;
    // visual effect of "fwd+strafe" like motion
    float calc_yaw = 0;
    if (mstate_real & mcClimb)
    {
        if (g_LadderOrient())
            return;
    }
    switch (mstate_rl & mcAnyMove)
    {
    case mcLStrafe:
        calc_yaw = +l_strafe_yaw; //+PI_DIV_3-EPS_L;
        break;
    case mcRStrafe:
        calc_yaw = -r_strafe_yaw; //-PI_DIV_4+EPS_L;
        break;
    }

    // lerp angle for "effect" and capture torso data from camera
    angle_lerp(r_model_yaw_delta, calc_yaw, PI_MUL_4, dt);

    // build matrix
    Fmatrix mXFORM;
    mXFORM.rotateY(-(r_model_yaw + r_model_yaw_delta));
    mXFORM.c.set(Position());
    XFORM().set(mXFORM);
    VERIFY(_valid(XFORM()));

    //-------------------------------------------------

    float tgt_roll = 0.f;
    if (mstate_rl & mcLookout)
    {
        tgt_roll = (mstate_rl & mcLLookout) ? -ACTOR_LLOOKOUT_ANGLE : ACTOR_RLOOKOUT_ANGLE;

        if ((mstate_rl & mcLLookout) && (mstate_rl & mcRLookout))
            tgt_roll = 0.0f;
    }
    if (!fsimilar(tgt_roll, r_torso_tgt_roll, EPS))
    {
        const float actorHeight = CurrentHeight > 0.f ? CurrentHeight : CameraHeight();
        r_torso_tgt_roll =
            angle_inertion_var(r_torso_tgt_roll, tgt_roll, 0.f, actorHeight * PI_MUL_2, PI_DIV_2, dt);
        r_torso_tgt_roll = angle_normalize_signed(r_torso_tgt_roll);
    }
}
float CActor::LookoutFactor() const { return clampr(r_torso.roll / ACTOR_RLOOKOUT_ANGLE, -1.f, 1.f); }

bool CActor::g_LadderOrient()
{
    Fvector leader_norm;
    character_physics_support()->movement()->GroundNormal(leader_norm);
    if (_abs(leader_norm.y) > M_SQRT1_2)
        return false;
    // leader_norm.y=0.f;
    float mag = leader_norm.magnitude();
    if (mag < EPS_L)
        return false;
    leader_norm.div(mag);
    leader_norm.invert();
    Fmatrix M;
    M.set(Fidentity);
    M.k.set(leader_norm);
    M.j.set(0.f, 1.f, 0.f);
    generate_orthonormal_basis1(M.k, M.j, M.i);
    M.i.invert();
    // M.j.invert();

    // Fquaternion q1,q2,q3;
    // q1.set(XFORM());
    // q2.set(M);
    // q3.slerp(q1,q2,dt);
    // Fvector angles1,angles2,angles3;
    // XFORM().getHPB(angles1.x,angles1.y,angles1.z);
    // M.getHPB(angles2.x,angles2.y,angles2.z);
    ////angle_lerp(angles3.x,angles1.x,angles2.x,dt);
    ////angle_lerp(angles3.y,angles1.y,angles2.y,dt);
    ////angle_lerp(angles3.z,angles1.z,angles2.z,dt);

    // angles3.lerp(angles1,angles2,dt);
    ////angle_lerp(angles3.y,angles1.y,angles2.y,dt);
    ////angle_lerp(angles3.z,angles1.z,angles2.z,dt);
    // angle_lerp(angles3.x,angles1.x,angles2.x,dt);
    // XFORM().setHPB(angles3.x,angles3.y,angles3.z);
    Fvector position;
    position.set(Position());
    // XFORM().rotation(q3);
    VERIFY2(_valid(M), "Invalide matrix in g_LadderOrient");
    XFORM().set(M);
    VERIFY2(_valid(position), "Invalide position in g_LadderOrient");
    Position().set(position);
    VERIFY(_valid(XFORM()));
    return true;
}
// ****************************** Update actor orientation according to camera orientation
void CActor::g_cl_Orientate(u32 mstate_rl, float dt)
{
    // capture camera into torso (only for FirstEye & LookAt cameras)
    if (eacFreeLook != cam_active)
    {
        r_torso.yaw = cam_Active()->GetWorldYaw();
        r_torso.pitch = cam_Active()->GetWorldPitch();
    }
    else
    {
        r_torso.yaw = cam_FirstEye()->GetWorldYaw();
        r_torso.pitch = cam_FirstEye()->GetWorldPitch();
    }

    unaffected_r_torso.yaw = r_torso.yaw;
    unaffected_r_torso.pitch = r_torso.pitch;
    unaffected_r_torso.roll = r_torso.roll;

    CWeaponMagazined* pWM = smart_cast<CWeaponMagazined*>(
        inventory().GetActiveSlot() != NO_ACTIVE_SLOT ? inventory().ItemFromSlot(inventory().GetActiveSlot()) : nullptr);
    if (pWM && pWM->GetCurrentFireMode() == 1 && eacFirstEye != cam_active)
    {
        Fvector dangle = weapon_recoil_last_delta();
        r_torso.yaw = unaffected_r_torso.yaw + dangle.y;
        r_torso.pitch = unaffected_r_torso.pitch + dangle.x;
    }

    // если есть движение - выровнять модель по камере
    if (mstate_rl & mcAnyMove)
    {
        r_model_yaw = angle_normalize(r_torso.yaw);
        mstate_real &= ~mcTurn;
    }
    else
    {
        const float ty = angle_normalize(r_torso.yaw);
        const float yaw_delta = angle_difference_signed(r_model_yaw, ty);
        if (_abs(yaw_delta) > PI_DIV_6)
        {
            r_model_yaw = angle_normalize(ty + (yaw_delta > 0.f ? PI_DIV_6 : -PI_DIV_6));
            r_model_yaw_dest = ty;
            mstate_real |= mcTurn;
        }
        if (angle_difference(r_model_yaw, r_model_yaw_dest) < EPS_L)
        {
            mstate_real &= ~mcTurn;
        }
        if (mstate_rl & mcTurn)
        {
            angle_lerp(r_model_yaw, r_model_yaw_dest, PI_MUL_2, dt);
        }
    }
}

void CActor::g_sv_Orientate(u32 /**mstate_rl**/, float /**dt**/)
{
    r_model_yaw = NET_Last.o_model;

    r_torso.yaw = unaffected_r_torso.yaw;
    r_torso.pitch = unaffected_r_torso.pitch;
    r_torso.roll = unaffected_r_torso.roll;

    CWeaponMagazined* pWM = smart_cast<CWeaponMagazined*>(
        inventory().GetActiveSlot() != NO_ACTIVE_SLOT ? inventory().ItemFromSlot(inventory().GetActiveSlot()) : nullptr);
    if (pWM && pWM->GetCurrentFireMode() == 1 /* && eacFirstEye != cam_active*/)
    {
        Fvector dangle = weapon_recoil_last_delta();
        r_torso.yaw += dangle.y;
        r_torso.pitch += dangle.x;
        r_torso.roll += dangle.z;
    }
}

bool isActorAccelerated(u32 mstate, bool ZoomMode)
{
    bool res = false;
    if (mstate & mcAccel)
        res = false;
    else
        res = true;

    if (mstate & (mcCrouch | mcClimb | mcJump | mcLanding | mcLanding2))
        return res;
    if (mstate & mcLookout || ZoomMode)
        return false;
    return res;
}

bool CActor::CanAccelerate()
{
    bool can_accel = !conditions().IsLimping() && !character_physics_support()->movement()->PHCapture() &&
        (m_time_lock_accel < Device.dwTimeGlobal);

    return can_accel;
}

bool CActor::CanRun()
{
    bool can_run = !IsZoomAimingMode() && !(mstate_real & mcLookout);
    return can_run;
}

bool CActor::CanSprint()
{
    bool can_Sprint = CanAccelerate() && !conditions().IsCantSprint() && Game().PlayerCanSprint(this) && CanRun() &&
        !(mstate_real & mcLStrafe || mstate_real & mcRStrafe) && InventoryAllowSprint();

    // Nobody sprints through half a metre of water.
    if (character_physics_support()->movement()->WaterDepth() > da_water_actor_cfg().sprint_depth)
        return false;

    return can_Sprint && (m_block_sprint_counter <= 0);
}

bool CActor::CanJump()
{
    bool can_Jump = !character_physics_support()->movement()->PHCapture() && ((mstate_real & mcJump) == 0) &&
        (m_fJumpTime <= 0.f) && !m_bJumpKeyPressed && !IsZoomAimingMode();

    // ...and nobody jumps out of it either, once it is up past the thighs.
    if (character_physics_support()->movement()->WaterDepth() > da_water_actor_cfg().jump_depth)
        return false;

    return can_Jump;
}

bool CActor::CanMove()
{
    if (conditions().IsCantWalk())
    {
        if (mstate_wishful & mcAnyMove)
        {
            CurrentGameUI()->AddCustomStatic("cant_walk", true);
        }
        return false;
    }
    if (IsTalking())
        return false;
    else
        return true;
}

void CActor::StopAnyMove()
{
    mstate_wishful &= ~mcAnyMove;
    mstate_real &= ~mcAnyMove;

    if (this == Level().CurrentViewEntity())
    {
        g_player_hud->OnMovementChanged((EMoveCommand)0);
    }
}

bool CActor::is_jump() { return ((mstate_real & (mcJump | mcFall | mcLanding | mcLanding2)) != 0); }
//максимальный переносимы вес
float CActor::MaxCarryWeight() const
{
    float res = inventory().GetMaxWeight();
    res += get_additional_weight();
    return res;
}

float CActor::MaxWalkWeight() const
{
    float max_w = CActor::conditions().MaxWalkWeight();
    max_w += get_additional_weight();
    return max_w;
}

#include "Artefact.h"
float CActor::get_additional_weight() const
{
    float res = 0.0f;
    CCustomOutfit* outfit = GetOutfit();
    if (outfit)
    {
        res += outfit->m_additional_weight * outfit->GetCondition();
    }

    for (TIItemContainer::const_iterator it = inventory().m_belt.begin(); inventory().m_belt.end() != it; ++it)
    {
        CArtefact* artefact = smart_cast<CArtefact*>(*it);
        if (artefact)
            res += artefact->AdditionalInventoryWeight() * artefact->GetCondition();
    }

    PIItem backpackItem = inventory().ItemFromSlot(BACKPACK_SLOT);
    CArtefact* backpackArtefact = smart_cast<CArtefact*>(backpackItem);
    if (backpackArtefact)
        res += backpackArtefact->AdditionalInventoryWeight() * backpackArtefact->GetCondition();
    else
    {
        // Keep native x64 backpack items compatible with addons while preserving Dead Air's SCRPTART slot behavior.
        CBackpack* backpack = smart_cast<CBackpack*>(backpackItem);
        if (backpack)
            res += backpack->m_additional_weight * backpack->GetCondition();
    }

    return res;
}
