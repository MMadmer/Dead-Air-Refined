#include "StdAfx.h"
#include "da_gamepad_feedback.h"

#include "Actor.h"
#include "Inventory.h"
#include "Weapon.h"
#include "xrEngine/CameraBase.h"
#include "xrMessages.h"
#include "ActorBackpack.h"

#include "Level.h"
#include "GameUI.h"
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

namespace
{
// The boxes of the character.
class CharacterBoxes final : public StanceBody
{
public:
    explicit CharacterBoxes(CPHMovementControl& control) : m_control(control) {}

    bool Take(Stance stance) override
    {
        if (stance != Stance::Upright)
            m_control.EnableCharacter();
        return m_control.ActivateBoxDynamic(u32(stance));
    }

private:
    CPHMovementControl& m_control;
};
} // namespace

IC static void generate_orthonormal_basis1(const Fvector& dir, Fvector& updir, Fvector& right)
{
    right.crossproduct(dir, updir); //. <->
    right.normalize();
    updir.crossproduct(right, dir);
}

MoveSense CActor::SenseMovement(u32 wish)
{
    CPHMovementControl& control = *character_physics_support()->movement();
    const SDaWaterActorCfg& water = da_water_actor_cfg();
    const float depth = control.WaterDepth();
    const bool drags = control.PHCapture();

    MoveSense sense;
    switch (control.Environment())
    {
    case CPHMovementControl::peOnGround: sense.support = SupportKind::Ground; break;
    case CPHMovementControl::peAtWall: sense.support = SupportKind::Surface; break;
    case CPHMovementControl::peInAir: sense.support = SupportKind::None; break;
    }
    sense.alive = g_Alive();
    sense.seated = m_holder;
    sense.bodiless = psActorFlags.test(AF_NO_CLIP);
    sense.wades = depth > water.ankle;
    sense.aims = IsZoomAimingMode();
    sense.may_walk = !conditions().IsCantWalk() && !IsTalking();
    sense.may_run = !conditions().IsLimping() && !drags && m_time_lock_accel < Device.dwTimeGlobal;
    // The breath for a sprint is judged when one is asked for: the answer remembers the last one.
    sense.may_sprint = (wish & mcSprint) && !conditions().IsCantSprint() && InventoryAllowSprint() &&
        depth <= water.sprint_depth && m_block_sprint_counter <= 0;
    sense.may_jump = !drags && depth <= water.jump_depth;
    return sense;
}

GaitLoad CActor::Burden(u32 state) const
{
    GaitLoad load;
    load.carried = inventory().TotalWeight();
    load.carried_freely = MaxWalkWeight();
    if (state & mcSprint)
    {
        if (const PIItem item = inventory().ActiveItem())
        {
            load.in_hands = item->Weight();
            if (smart_cast<const CWeaponMagazined*>(item))
                load.weapon = load.in_hands;
        }
        if (const CCustomOutfit* outfit = GetOutfit())
            load.outfit = outfit->Weight();
    }

    const SDaWaterActorCfg& water = da_water_actor_cfg();
    const float depth = character_physics_support()->movement()->WaterDepth();
    load.water = clampr((depth - water.ankle) / _max(water.wade_full - water.ankle, EPS_S), 0.f, 1.f);
    load.water_pace = water.wade_speed_min;

    if (const CBackpack* backpack = GetBackpack())
    {
        load.backpack = backpack->m_fWalkAccel;
        if (load.carried > MaxCarryWeight())
            load.backpack *= backpack->m_fOverweightWalkK;
    }
    return load;
}

// Headed where the player looks in this frame: his model turns after the view, and only once he moves.
BodyFrame CActor::WalkFrame()
{
    BodyFrame frame;
    frame.position.set(Position());
    frame.forward.setHP((eacFreeLook == cam_active ? cam_FirstEye() : cam_Active())->GetWorldYaw(), 0.f);
    return frame;
}

void CActor::PlanMovement(u32 wish, Fvector& accel, float& jump, float dt)
{
    DrawStowed();

    CPHMovementControl& control = *character_physics_support()->movement();
    CharacterBoxes boxes(control);
    const PlayerMovement::Request request =
        m_movement.Plan(wish, m_command.Stick(), SenseMovement(wish), boxes, dt);
    AnswerMovement(request.news);

    accel.set(request.way);
    if (request.jumps)
    {
        const CBackpack* backpack = GetBackpack();
        jump = backpack ? m_gait.jump * backpack->m_fJumpSpeed : m_gait.jump;
        control.SetJumpUpVelocity(jump);
        if (!GodMode())
            conditions().ConditionJump(inventory().TotalWeight() / MaxCarryWeight());
    }
    if (request.paced)
    {
        const u32 state = MovingState();
        const float scale = m_gait.walk * m_gait.Share(state, request.runs, Burden(state)) *
            m_gait.StickShare(m_command.Stick().magnitude, state, IsZoomAimingMode()) / accel.magnitude();
        accel.mul(scale);
        ShakeStep(state & ~m_movement.LastBits(), scale);
    }
    WalkFrame().matrix().transform_dir(accel);
}

void CActor::SettleMovement(u32 wish, float dt)
{
    CPHMovementControl& control = *character_physics_support()->movement();
    CharacterBoxes boxes(control);
    MoveContact contact;
    contact.landed = control.gcontact_Was;
    contact.speed = control.GetContactSpeed();
    contact.hurts = !fis_zero(control.gcontact_HealthLost);
    contact.pace = control.GetVelocityActual();
    AnswerMovement(m_movement.Settle(wish, SenseMovement(wish), contact, boxes, dt));
}

// What else happens when the movement changes.
void CActor::AnswerMovement(u32 news)
{
    if (!news)
        return;

    if (news & PlayerMovement::Stopped)
    {
        if (conditions().IsCantWalk())
            CurrentGameUI()->AddCustomStatic("cant_walk", true);
        StopAnyMove();
    }
    if (news & PlayerMovement::LadderLeft)
    {
        cam_UnsetLadder();
        if (g_Alive())
            SetWeaponHideState(INV_STATE_LADDER, false);
    }
    if (news & PlayerMovement::LadderTaken)
    {
        cam_SetLadder();
        SetWeaponHideState(INV_STATE_LADDER, true);
    }
    if (news & PlayerMovement::RollEnded)
        ReturnHands();
    if (news & (PlayerMovement::LandedSoft | PlayerMovement::LandedHard))
    {
        GamepadFeel::Landing(character_physics_support()->movement()->GetContactSpeed());
        if (const auto& listener =
                callback(news & PlayerMovement::LandedSoft ? GameObject::eActorLand1 : GameObject::eActorLand2))
            listener(lua_game_object());
    }
}

void CActor::ShakeStep(u32 begun, float scale)
{
    // Effector names are part of the content contract: the original engine asks for
    // sprint/move_fwd/move_back and the shipped anim set has none of them, so only the
    // two strafe effectors ever play. Renaming them to the files that do exist
    // (go_front/go_back) revived a camera and HUD lurch on every forward/back step.
    struct Step
    {
        u32 bit;
        pcstr effect;
    };
    constexpr Step steps[]{
        {mcSprint, "camera_effects" DELIMITER "actor_move" DELIMITER "sprint.anm"},
        {mcLStrafe, "camera_effects" DELIMITER "actor_move" DELIMITER "strafe_left.anm"},
        {mcRStrafe, "camera_effects" DELIMITER "actor_move" DELIMITER "strafe_right.anm"},
        {mcFwd, "camera_effects" DELIMITER "actor_move" DELIMITER "move_fwd.anm"},
        {mcBack, "camera_effects" DELIMITER "actor_move" DELIMITER "move_back.anm"},
    };
    const auto step = std::ranges::find_if(steps, [begun](const Step& it) { return begun & it.bit; });
    if (scale <= EPS || step == std::end(steps) || Cameras().GetCamEffector(eCEActorMoving))
        return;

    string_path path;
    if (!FS.exist(path, "$game_anims$", step->effect))
        return;
    CAnimatorCamLerpEffectorConst* shake = xr_new<CAnimatorCamLerpEffectorConst>();
    shake->SetFactor(scale / 70.f);
    shake->SetType(eCEActorMoving);
    shake->SetHudAffect(false);
    shake->SetCyclic(false);
    shake->Start(step->effect);
    Cameras().AddCamEffector(shake);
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
    if (mstate_rl & mcClimb)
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
    const BodyFrame frame = WalkFrame();
    if (_abs(frame.height(leader_norm)) > M_SQRT1_2)
        return false;
    float mag = leader_norm.magnitude();
    if (mag < EPS_L)
        return false;
    leader_norm.div(mag);
    leader_norm.invert();
    Fmatrix M;
    M.set(Fidentity);
    M.k.set(leader_norm);
    M.j.set(frame.up);
    generate_orthonormal_basis1(M.k, M.j, M.i);
    M.i.invert();

    ////angle_lerp(angles3.y,angles1.y,angles2.y,dt);
    ////angle_lerp(angles3.z,angles1.z,angles2.z,dt);
    Fvector position;
    position.set(Position());
    VERIFY2(_valid(M), "Invalide matrix in g_LadderOrient");
    XFORM().set(M);
    VERIFY2(_valid(position), "Invalide position in g_LadderOrient");
    Position().set(position);
    VERIFY(_valid(XFORM()));
    return true;
}
// ****************************** Update actor orientation according to camera orientation
void CActor::LookWithCamera()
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
}

void CActor::g_cl_Orientate(u32 mstate_rl, float dt)
{
    LookWithCamera();

    // если есть движение - выровнять модель по камере
    if (mstate_rl & mcAnyMove)
    {
        r_model_yaw = angle_normalize(r_torso.yaw);
        m_movement.Turn(false);
    }
    else
    {
        const float ty = angle_normalize(r_torso.yaw);
        const float yaw_delta = angle_difference_signed(r_model_yaw, ty);
        bool turns = mstate_rl & mcTurn;
        if (_abs(yaw_delta) > PI_DIV_6)
        {
            r_model_yaw = angle_normalize(ty + (yaw_delta > 0.f ? PI_DIV_6 : -PI_DIV_6));
            r_model_yaw_dest = ty;
            turns = true;
        }
        if (angle_difference(r_model_yaw, r_model_yaw_dest) < EPS_L)
            turns = false;
        m_movement.Turn(turns);
        if (mstate_rl & mcTurn)
        {
            angle_lerp(r_model_yaw, r_model_yaw_dest, PI_MUL_2, dt);
        }
    }
}

void CActor::StopAnyMove()
{
    m_movement.StopWalking();
    if (this == Level().CurrentViewEntity())
        g_player_hud->OnMovementChanged(EMoveCommand(0));
}

bool CActor::is_jump() const { return MovingState() & (mcJump | mcFall | mcLanding | mcLanding2); }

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
