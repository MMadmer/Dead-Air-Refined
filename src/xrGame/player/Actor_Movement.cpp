#include "StdAfx.h"
#include "item/da_gamepad_feedback.h"

#include "player/Actor.h"
#include "item/Inventory.h"
#include "xrEngine/CameraBase.h"
#include "item/ActorBackpack.h"

#include "object/Level.h"
#include "player/ActorCondition.h"
#include "player/CharacterBoxes.h"
#include "item/WeaponMagazined.h"
#include "item/CustomOutfit.h"
#include "object/CharacterPhysicsSupport.h"
#include "item/ActorEffector.h"
#include "item/player_hud.h"
#include "object/PHMovementControl.h"
#include "object/da_water_actor.h"
#include "base/actor_defs.h"
#include "base/ModEvents.h"
#include "level/Actor_Flags.h"
#include "item/CameraEffector.h"
#include "Common/math/Damp.h"
#include "Common/world/BodyFrame.h"
#include "object/Entity.h"
#include "object/GameObject.h"
#include "item/inventory_item.h"
#include "item/InventoryOwner.h"
#include "item/item_list.h"
#include "item/worn_artefacts.h"
#include "player/Gait.h"
#include "item/HandsDirector.h"
#include "item/HandsHold.h"
#include "player/PlayerCommand.h"
#include "player/PlayerData.h"
#include "player/PlayerMovement.h"
#include "object/Screen.h"
#include "object/seats/SeatOccupant.h"
#include "xrEngine/IGame_Level.h"
#include "xrPhysics/IElevatorState.h"
#include "xrPhysics/IPHWorld.h"
#include "base/inventory_space.h"
#include "object/script_game_object.h"

namespace
{
// configs\engine\player_view.ltx
struct PlayerStepShakeData
{
    shared_str sprint, left, right, forward, back;
    float whole_at;

    void Read(const Tuning::Section& in)
    {
        in(sprint, "sprint");
        in(left, "left");
        in(right, "right");
        in(forward, "forward");
        in(back, "back");
        in(whole_at, "whole_at", EPS);
    }
};
const Tuning::Table<PlayerStepShakeData> g_player_step_shake{"engine_player_step_shake"};

// The start the view gives with a step. The names are part of the content contract: the original game asks for sprint,
// move_fwd and move_back, and its animations have none of them, so only the two of the strafes ever play. The files that
// are there under other names (go_front, go_back) would make the camera and the hands lurch on every step.
struct ShakingStep
{
    u32 bit;
    shared_str PlayerStepShakeData::* effect;
};
constexpr ShakingStep shaking_steps[]{
    {mcSprint, &PlayerStepShakeData::sprint},
    {mcLStrafe, &PlayerStepShakeData::left},
    {mcRStrafe, &PlayerStepShakeData::right},
    {mcFwd, &PlayerStepShakeData::forward},
    {mcBack, &PlayerStepShakeData::back},
};

struct PlayerLeanData
{
    float angle, speed, slows_from, way_speed, steep_ladder;

    void Read(const Tuning::Section& in)
    {
        in(angle, "angle", 0.1f);
        in(speed, "speed");
        in(slows_from, "slows_from", EPS);
        in(way_speed, "way_speed");
        in(steep_ladder, "steep_ladder");
    }
};
const Tuning::Table<PlayerLeanData> g_player_lean{"engine_player_lean"};
} // namespace

IC static void generate_orthonormal_basis1(const Fvector& dir, Fvector& updir, Fvector& right)
{
    right.crossproduct(dir, updir); //. <->
    right.normalize();
    updir.crossproduct(right, dir);
}

MoveSense CActor::SenseMovement()
{
    CPHMovementControl& control = *character_physics_support()->movement();
    const SDaWaterActorCfg& water = da_water_actor_cfg();
    const float depth = control.WaterDepth();
    const bool drags = control.PHCapture();

    MoveSense sense;
    switch (control.Environment())
    {
    case peOnGround: sense.support = SupportKind::Ground; break;
    case peAtWall: sense.support = SupportKind::Surface; break;
    case peInAir: sense.support = SupportKind::None; break;
    }
    sense.alive = g_Alive();
    sense.seated = bool(sitting());
    sense.bodiless = psActorFlags.test(AF_NO_CLIP);
    sense.wades = depth > water.ankle;
    sense.aims = IsZoomAimingMode();
    sense.may_walk = !conditions().IsCantWalk() && !IsTalking();
    sense.may_run = !conditions().IsLimping() && !drags && m_time_lock_accel < Device.dwTimeGlobal;
    sense.may_jump = !drags && depth <= water.jump_depth;
    if (IElevatorState* const ladder = control.ElevatorState())
        if (const float headroom = ladder->Headroom(); headroom > 0.f)
            sense.lowered = CharacterBoxes(control).Under(headroom);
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
    frame.forward.setHP(LookCamera().GetWorldYaw(), 0.f);
    return frame;
}

// (metres a second, up)
static const ModEvents::Event s_jumped{"actor_on_jump"};

void CActor::PlanMovement(u32 wish, Fvector& accel, float& jump, float dt)
{
    CPHMovementControl& control = *character_physics_support()->movement();
    CharacterBoxes boxes(control);
    MoveSense sense = SenseMovement();
    // The breath is judged once an update, and only when a sprint is asked for: the answer remembers the last one.
    sense.may_sprint = (wish & mcSprint) && !conditions().IsCantSprint() && InventoryAllowSprint() &&
        control.WaterDepth() <= da_water_actor_cfg().sprint_depth && m_block_sprint_counter <= 0;
    // Who jumps at the end of a ladder wants onto what is over it, not off it. A ledge out of its reach he climbs.
    if (m_movement.Mode() == MoveMode::Ladder)
        if (const IElevatorState* const ladder = control.ElevatorState(); ladder && ladder->LeadsOver())
            sense.may_jump = false;
    wish = PlanParkour(wish, sense, dt);
    const PlayerMovement::Request request = m_movement.Plan(wish, m_command.Stick(), sense, boxes, dt);
    AnswerMovement(request.news);

    accel.set(request.way);
    if (request.jumps)
    {
        const CBackpack* backpack = GetBackpack();
        const float carried = inventory().TotalWeight();
        const float pace = control.GetFlatVelocityActual();
        jump = m_gait.JumpSpeed(pace, carried, physics_world()->Gravity()) * (backpack ? backpack->m_fJumpSpeed : 1.f);
        control.SetJumpUpVelocity(jump);
        if (!GodMode())
            conditions().ConditionJump(carried / MaxCarryWeight());
        // (A script may move him or kill him: not in the middle of his step.)
        if (s_jumped.heard())
            ModEvents::Later([jump] { s_jumped.tell(jump); });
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
    AnswerMovement(m_movement.Settle(wish, SenseMovement(), contact, boxes, dt));
    if (m_movement.Rolls())
    {
        // What bears him takes the place he rolls from along.
        m_roll_from.mad(control.SupportVelocity(), dt);
        const bool stands = !(wish & mcCrouch) && boxes.Fits(Stance::Upright);
        m_roll_stands = Damp::follow(m_roll_stands, stands ? 1.f : 0.f, Damp::left(g_player_fall_roll->stands_in, dt));
    }
}

// What else happens when the movement changes.
void CActor::AnswerMovement(u32 news)
{
    // Something stronger than the parkour has taken him.
    if ((m_act.IsCarried() && !m_movement.Climbs()) || (IsSliding() && !m_movement.Slides()))
    {
        if (g_Alive() && !sitting())
            LeaveAct();
        else
            DropAct();
    }
    if (!news)
        return;

    if (news & PlayerMovement::Stopped)
    {
        if (conditions().IsCantWalk())
            screen::notice("cant_walk", true);
        StopAnyMove();
    }
    if (news & PlayerMovement::LadderLeft)
    {
        cam_UnsetLadder();
        m_ladder_hands.give_back();
    }
    if (news & PlayerMovement::LadderTaken)
    {
        cam_SetLadder();
        m_ladder_hands.take({.owner = hands::Owner::Ladder, .left_item = true});
    }
    if (news & PlayerMovement::RollEnded)
        EndFallRoll();
    if (news & (PlayerMovement::LandedSoft | PlayerMovement::LandedHard))
    {
        m_landing_speed = character_physics_support()->movement()->GetContactSpeed();
        GamepadFeel::Landing(m_landing_speed);
        if (const auto& listener =
                callback(news & PlayerMovement::LandedSoft ? GameObject::eActorLand1 : GameObject::eActorLand2))
            listener(lua_game_object());
    }
}

void CActor::FindShakingSteps()
{
    m_shaking_steps = 0;
    string_path path;
    for (const ShakingStep& step : shaking_steps)
    {
        if (FS.exist(path, "$game_anims$", ((*g_player_step_shake).*step.effect).c_str()))
            m_shaking_steps |= step.bit;
    }
}

void CActor::ShakeStep(u32 begun, float scale)
{
    const auto step = std::ranges::find_if(shaking_steps, [begun](const ShakingStep& it) { return begun & it.bit; });
    if (scale <= EPS || step == std::end(shaking_steps) || !(m_shaking_steps & step->bit) ||
        Cameras().GetCamEffector(eCEActorMoving))
        return;

    CAnimatorCamLerpEffectorConst* shake = xr_new<CAnimatorCamLerpEffectorConst>();
    shake->SetFactor(scale / g_player_step_shake->whole_at);
    shake->SetType(eCEActorMoving);
    shake->SetHudAffect(false);
    shake->SetCyclic(false);
    shake->Start(((*g_player_step_shake).*step->effect).c_str());
    Cameras().AddCamEffector(shake);
}

#define ACTOR_ANIM_SECT "actor_animation"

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
    angle_lerp(r_model_yaw_delta, calc_yaw, deg2rad(g_player_lean->way_speed), dt);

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
        tgt_roll = (mstate_rl & mcLLookout) ? -deg2rad(g_player_lean->angle) : deg2rad(g_player_lean->angle);

        if ((mstate_rl & mcLLookout) && (mstate_rl & mcRLookout))
            tgt_roll = 0.0f;
    }
    if (!fsimilar(tgt_roll, r_torso_tgt_roll, EPS))
    {
        const float actorHeight = CurrentHeight > 0.f ? CurrentHeight : CameraHeight();
        r_torso_tgt_roll =
            angle_inertion_var(r_torso_tgt_roll, tgt_roll, 0.f, actorHeight * deg2rad(g_player_lean->speed),
                deg2rad(g_player_lean->slows_from), dt);
        r_torso_tgt_roll = angle_normalize_signed(r_torso_tgt_roll);
    }
}
float CActor::LookoutFactor() const { return clampr(r_torso.roll / deg2rad(g_player_lean->angle), -1.f, 1.f); }

bool CActor::g_LadderOrient()
{
    Fvector leader_norm;
    character_physics_support()->movement()->GroundNormal(leader_norm);
    const BodyFrame frame = WalkFrame();
    if (_abs(frame.height(leader_norm)) > g_player_lean->steep_ladder)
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
    r_torso.yaw = LookCamera().GetWorldYaw();
    r_torso.pitch = LookCamera().GetWorldPitch();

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
    float res = conditions().Boosted(eBoostMaxWeight, inventory().GetMaxWeight());
    res += get_additional_weight();
    return res;
}

float CActor::MaxWalkWeight() const
{
    float max_w = CActor::conditions().MaxWalkWeight();
    max_w += get_additional_weight();
    return max_w;
}

#include "item/Artefact.h"
float CActor::get_additional_weight() const
{
    float res = 0.0f;
    CCustomOutfit* outfit = GetOutfit();
    if (outfit)
    {
        res += outfit->m_additional_weight * outfit->GetCondition();
    }

    for_each_worn_artefact(inventory(), [&res](const CArtefact& artefact) {
        res += artefact.AdditionalInventoryWeight() * artefact.GetCondition();
    });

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
