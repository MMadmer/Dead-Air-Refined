#include "StdAfx.h"
#include "player/Actor.h"
#include "player/ActorCondition.h"
#include "xrEngine/CameraBase.h"
#include "object/seats/Seat.h"

#include "item/Weapon.h"
#include "item/Inventory.h"

#include "xrEngine/camera/CameraRig.h"
#include "object/Level.h"

#include "object/CharacterPhysicsSupport.h"
#include "player/EffectorShot.h"

#include "object/PHMovementControl.h"
#include "xrPhysics/IElevatorState.h"
#include "level/Actor_Flags.h"
#include "player/CameraClearance.h"
#include "Common/math/Damp.h"
#include "xrEngine/camera/CameraPose.h"
#include "base/actor_defs.h"
#include "item/CameraEffector.h"
#include "Common/math/BoxSweep.h"
#include "object/entity_alive.h"
#include "object/EntityCondition.h"
#include "object/GameObject.h"
#include "item/InventoryOwner.h"
#include "player/PdaInHands.h"
#include "player/PlayerData.h"
#include "player/PlayerMovement.h"
#include "object/seats/SeatDef.h"
#include "object/seats/SeatOccupant.h"
#include "xrEngine/IGame_Level.h"

#include <optional>

namespace
{
// configs\engine\player_view.ltx
struct PlayerEyeData
{
    float lowest_middle;
    int lean_steps;
    float upright_short, height_follows, step_speed, step_behind;
    float ladder_look, ladder_turn_left, ladder_turned;

    void Read(const Tuning::Section& in)
    {
        in(lowest_middle, "lowest_middle");
        in(lean_steps, "lean_steps", 1);
        in(upright_short, "upright_short");
        in(height_follows, "height_follows", 0.f, 60.f);
        in(step_speed, "step_speed");
        in(step_behind, "step_behind", 0.f);
        in(ladder_look, "ladder_look");
        in(ladder_turn_left, "ladder_turn_left", 0.f, 1.f);
        in(ladder_turned, "ladder_turned");
    }
};
const Tuning::Table<PlayerEyeData> g_player_eye{"engine_player_eye"};

struct CameraYawRotationState
{
    float speed{};
    float remaining{-1.f};
    bool active{};
};

CameraYawRotationState cameraYawRotation;
CameraYawRotationState cameraPitchRotation;

float ConsumeCameraRotation(CameraYawRotationState& state, float dt)
{
    if (!state.active)
        return 0.f;

    const float step = state.remaining < 0.f ? dt : std::min(dt, state.remaining);
    if (state.remaining >= 0.f)
    {
        state.remaining -= step;
        if (state.remaining <= EPS_S)
            state.active = false;
    }

    return deg2rad(state.speed) * step;
}

float ConsumeCameraYawRotation(float dt) { return ConsumeCameraRotation(cameraYawRotation, dt); }
float ConsumeCameraPitchRotation(float dt) { return ConsumeCameraRotation(cameraPitchRotation, dt); }

void ConfigureCameraRotation(CameraYawRotationState& state, float speedDegreesPerSecond, float durationSeconds)
{
    state.speed = speedDegreesPerSecond;
    state.remaining = durationSeconds;
    state.active = !fis_zero(speedDegreesPerSecond) && (durationSeconds < 0.f || durationSeconds > EPS_S);
}

// The head leans along an arc round the middle of the body; `lean` is the angle on it, half of the torso's roll.
Fvector head_at(float height, float lean)
{
    const float radius = height * 0.5f;
    return { radius * std::sin(lean), radius * (1.f + std::cos(lean)), 0.f };
}

// The middle of the body of who has his eye so high; it is over the ground in a roll too, when the eye is by it.
float middle_at(float height) { return std::max(height * 0.5f, g_player_eye->lowest_middle); }

// The view tilts by half of the lean.
float tilt_at(float lean) { return lean * 0.5f; }

// The roll turns the view forward from the level, whatever it is lowered by, and banks it about its own way.
void roll_view(CameraPose& view, const BodyPose& roll)
{
    const float down = -std::asin(clampr(view.forward().y, -1.f, 1.f));
    Fmatrix turn;
    turn.rotation(Fvector{ 1.f, 0.f, 0.f }, roll.eye.turn - down);
    view.step(turn);
    turn.rotation(Fvector{ 0.f, 0.f, 1.f }, -roll.eye.bank);
    view.step(turn);
}

CameraPose eye_pose(float fov)
{
    CameraPose eye;
    eye.fov = fov;
    eye.aspect = Device.fASPECT;
    return eye;
}

BoxSweep::Box moved(BoxSweep::Box box, const Fvector& way)
{
    box.centre.add(way);
    return box;
}
}

void ConfigureActorCameraYawRotation(float speedDegreesPerSecond, float durationSeconds)
{
    ConfigureCameraRotation(cameraYawRotation, speedDegreesPerSecond, durationSeconds);
}

void ConfigureActorCameraPitchRotation(float speedDegreesPerSecond, float durationSeconds)
{
    ConfigureCameraRotation(cameraPitchRotation, speedDegreesPerSecond, durationSeconds);
}

void CActor::cam_Set(EActorCameras style)
{
    CCameraBase* old_cam = cam_Active();
    cam_active = style;
    old_cam->OnDeactivate();
    cam_Active()->OnActivate(old_cam);
}
void CActor::cam_SetLadder()
{
    CCameraBase* C = cameras[eacFirstEye];
    g_LadderOrient();
    float yaw = (-XFORM().k.getH());
    float& cam_yaw = C->yaw;
    float delta_yaw = angle_difference_signed(yaw, cam_yaw);

    const float limit = g_player_eye->ladder_look;
    if (-limit < delta_yaw && limit > delta_yaw)
    {
        yaw = cam_yaw + delta_yaw;
        float lo = (yaw - limit);
        float hi = (yaw + limit);
        C->lim_yaw[0] = lo;
        C->lim_yaw[1] = hi;
        C->bClampYaw = true;
    }
}
void CActor::camUpdateLadder(float dt)
{
    const float turned = 1.f - Damp::left_of_share(g_player_eye->ladder_turn_left, dt);

    if (!character_physics_support()->movement()->ElevatorState())
        return;
    if (cameras[eacFirstEye]->bClampYaw)
        return;
    float yaw = (-XFORM().k.getH());

    float& cam_yaw = cameras[eacFirstEye]->yaw;
    float delta = angle_difference_signed(yaw, cam_yaw);

    if (-g_player_eye->ladder_turned < delta && g_player_eye->ladder_turned > delta)
    {
        yaw = cam_yaw + delta;
        float lo = (yaw - g_player_eye->ladder_look);
        float hi = (yaw + g_player_eye->ladder_look);
        cameras[eacFirstEye]->lim_yaw[0] = lo;
        cameras[eacFirstEye]->lim_yaw[1] = hi;
        cameras[eacFirstEye]->bClampYaw = true;
    }
    else
    {
        cam_yaw += delta * turned;
    }

    IElevatorState* es = character_physics_support()->movement()->ElevatorState();
    if (es && es->State() == clbClimbingDown)
    {
        float& cam_pitch = cameras[eacFirstEye]->pitch;
        const float ldown_pitch = cameras[eacFirstEye]->lim_pitch.y;
        float delta = angle_difference_signed(ldown_pitch, cam_pitch);
        if (delta > 0.f)
            cam_pitch += delta * turned;
    }
}

void CActor::cam_UnsetLadder()
{
    CCameraBase* C = cameras[eacFirstEye];
    C->lim_yaw[0] = 0;
    C->lim_yaw[1] = 0;
    C->bClampYaw = false;
}
float CActor::CameraHeight()
{
    Fvector R;
    character_physics_support()->movement()->Box().getsize(R);
    return m_fCamHeightFactor * R.y;
}

float CActor::StandingEyeHeight()
{
    const Fbox& upright = character_physics_support()->movement()->Boxes()[0];
    return m_fCamHeightFactor * (upright.vMax.y - upright.vMin.y);
}

// `body` stands at the feet and is turned the way the player looks, `ahead` is how far the eye is before it and `late` how
// much the head is behind the body on a step.
void CActor::LookAroundEye(const Fmatrix& body, float height, float ahead, float late, float fov)
{
    const Fvector lean = head_at(height, r_torso_tgt_roll * 0.5f);
    Fbox region;
    region.invalidate();
    for (const Fvector& local : { Fvector{ 0.f, middle_at(height) - late, 0.f }, Fvector{ 0.f, height, 0.f }, lean,
             Fvector{ lean.x, lean.y - late, lean.z + ahead } })
    {
        Fvector point;
        body.transform_tiny(point, local);
        region.modify(point);
    }
    // The box may be turned any way, and slides aside.
    const BoxSweep::Box box = eye_box(eye_pose(fov));
    region.grow(box.centre.magnitude() + box.half.magnitude() + g_player_view->around);
    m_around_eye->gather(region, this, true);
}

// How far of the lean that is asked for the eye gets before it meets something.
float CActor::RoomToLean(const Fmatrix& body, float height, float wanted, float fov) const
{
    const auto eye_at = [&](float lean) {
        Fmatrix place;
        place.setXYZ(-r_torso.pitch, r_torso.yaw, tilt_at(lean));
        body.transform_tiny(place.c, head_at(height, lean));
        CameraPose eye = eye_pose(fov);
        eye.place(place);
        return eye;
    };
    const int parts = g_player_eye->lean_steps;
    float lean = 0.f;
    Fvector from = eye_box(eye_at(lean)).centre;
    for (int i = 1; i <= parts; ++i)
    {
        const float next = wanted * float(i) / float(parts);
        const CameraPose eye = eye_at(next);
        const BoxSweep::Box there = eye_box(eye);
        const Fvector way = there.centre - from;
        const BoxSweep::Box here = moved(there, -way);
        const float share = std::min(m_around_eye->free_share(here, way),
            m_around_eye->share_off_people(here, way, eye.forward(), body.j));
        if (share < 1.f)
            return lean + (next - lean) * share;
        lean = next;
        from = there.centre;
    }
    return wanted;
}

// The eye comes to its place from the middle of the body - up, then aside - and stays where it meets something.
void CActor::PlaceEye(const Fmatrix& body, float height, float late)
{
    CameraPose& view = cam_FirstEye()->pose;
    CameraPose eye = view;
    eye.aspect = Device.fASPECT;

    const BoxSweep::Box wanted = eye_box(eye);
    Fvector middle;
    body.transform_tiny(middle, Fvector{ 0.f, middle_at(height) - late, 0.f });
    const Fvector up = body.j * (eye.position - middle).dotproduct(body.j);

    BoxSweep::Box box = moved(wanted, middle - eye.position);
    m_around_eye->go(box, up);
    m_around_eye->go(box, wanted.centre - box.centre);
    m_around_eye->keep_off_people(box, eye.forward(), body.j);
    m_around_eye->get_out(box);
    view.position.add(box.centre - wanted.centre);
}

void CActor::TakeView() { cam_Update(0.f, currentFOV()); }

void CActor::cam_Update(float dt, float fFOV)
{
    if (this == Level().CurrentViewEntity())
    {
        CWeapon* const weapon = smart_cast<CWeapon*>(inventory().ActiveItem());
        const float hud_fov = cam_active != eacFirstEye ? HandsFovSetting() : weapon ? weapon->GetHudFov() :
            m_pda.IsShown() ? m_pda.HudFov() : HandsFovSetting();
        const float healthFactor = g_player_view->share_of(clampr(conditions().GetHealth(), 0.0f, 1.0f));
        psHUD_FOV = HandsHoldOn() ? 1.f : hud_fov * 100.0f / (Device.fFOV * healthFactor);
    }

    if (Seat* const seat = sitting().seat())
    {
        if (seat->def().allow_weapon)
            on_weapon_shot_update();
        LookFromSeat(*seat, fFOV);
        return;
    }

    if (this == Level().CurrentViewEntity())
    {
        // Yaw has to keep accumulating unwrapped: camUpdateLadder builds lim_yaw around the
        // camera's own running yaw, and CCameraFirstEye::Move clamps against it without any
        // wrap handling. Folding yaw into (-pi, pi] every frame put the value on the far side
        // of those limits near a +-pi ladder normal, so the next mouse input snapped the view
        // a radian sideways and walked the actor off the ladder. Only apply a real request.
        // A platform that turns takes the view of who stands on it along; the yaw of a camera is its heading inverted.
        const float yawDelta = ConsumeCameraYawRotation(dt) - character_physics_support()->movement()->SupportTurn() * dt;
        if (!fis_zero(yawDelta))
            cam_Active()->yaw += yawDelta;

        // Pitch, unlike yaw, has hard limits that the camera enforces on mouse input; a
        // scripted request must respect them or the view flips past vertical. lim_pitch is
        // authored data and is NOT guaranteed to be (low, high) - order the pair here, or a
        // reversed one turns clamping into "pin to a constant" and every request lands on
        // the same angle. Both zero means the camera runs unclamped; keep it upright anyway.
        const float pitchDelta = ConsumeCameraPitchRotation(dt);
        if (!fis_zero(pitchDelta))
        {
            CCameraBase* C = cam_Active();
            const float upright = PI_DIV_2 - g_player_eye->upright_short;
            float lo = std::min(C->lim_pitch.x, C->lim_pitch.y);
            float hi = std::max(C->lim_pitch.x, C->lim_pitch.y);
            if (fis_zero(lo) && fis_zero(hi))
            {
                lo = -upright;
                hi = upright;
            }
            C->pitch = clampr(C->pitch + pitchDelta, lo, hi);
        }
    }

    if (m_movement.Mode() == MoveMode::Ladder && (cam_active != eacFreeLook))
        camUpdateLadder(dt);
    on_weapon_shot_update();

    std::optional<BodyPose> roll;
    if (m_movement.Rolls())
        roll = RollNow();
    const bool eye_rolls = roll && cam_active == eacFirstEye;
    const std::optional<ActPose> act = PoseOfAct();
    const bool eye_acts = act && act->leads;
    Fvector eye_of_act{};
    if (eye_acts)
        act->frame.transform_tiny(eye_of_act, act->pose.eye.place);
    if (const LookLimit* const limit = LookNow())
        HoldLook(*limit, dt);

    // The height keeps after the body's.
    const float targetHeight = CameraHeight();
    if (eye_rolls)
        CurrentHeight = roll->eye.place.y * StandingEyeHeight();
    else if (eye_acts)
        CurrentHeight = eye_of_act.y - XFORM().c.y;
    else if (CurrentHeight < 0.0f)
        CurrentHeight = targetHeight;
    else
        CurrentHeight = Damp::follow(
            CurrentHeight, targetHeight, Damp::left_of_share(1.f - g_player_eye->height_follows / 60.f, dt));

    // The camera has turned since the player's turn; he leans aside by where it looks now.
    const bool current = this == Level().CurrentEntity();
    if (current)
        LookWithCamera();

    Fmatrix xform;
    xform.setXYZ(0, r_torso.yaw, 0);
    xform.translate_over(XFORM().c);

    // On a step up the eye comes after the body, and not far behind it.
    const float height = xform.c.y;
    if (!eye_acts && character_physics_support()->movement()->Environment() == peOnGround &&
        height > fPrevCamPos)
        fPrevCamPos = clampr(fPrevCamPos + dt * g_player_eye->step_speed, height - g_player_eye->step_behind, height);
    else
        fPrevCamPos = height;
    const float late = height - fPrevCamPos;

    // Who is carried (a climb over a ledge, a flight) goes through what he passes, his eye and the hands before it with him.
    const bool meets_things = current && !psActorFlags.test(AF_NO_CLIP) && !m_movement.Carried() && !eye_acts;
    const float ahead = eye_rolls ? roll->eye.place.z : 0.f;
    if (meets_things)
        LookAroundEye(xform, CurrentHeight, ahead, late, fFOV);
    if (current)
    {
        float lean = r_torso_tgt_roll * 0.5f;
        if (meets_things && !fis_zero(lean))
            lean = RoomToLean(xform, CurrentHeight, lean, fFOV);
        r_torso.roll = r_torso_tgt_roll = lean * 2.f;
        RenewLookTurns();
    }
    if (roll)
    {
        if (IKinematics* const skeleton = smart_cast<IKinematics*>(Visual()))
            m_posed_body.Show(*skeleton, character_ik_controller(), XFORM(), xform, *roll);
    }

    const float lean = r_torso.roll * 0.5f;
    Fvector point = head_at(CurrentHeight, lean);
    point.y -= late;
    point.z += ahead;
    xform.transform_tiny(point);
    if (eye_acts)
        point = eye_of_act;
    if (!eye_rolls)
        point.add(EyeLate(dt));
    if (act && !roll)
        ShowAct(*act, point);
    if (m_act.left > 0.f && (m_act.left -= dt) <= 0.f && !m_act.GoesOn() && !roll)
        m_posed_body.Leave(smart_cast<IKinematics*>(Visual()), character_ik_controller());
    Fvector dangle = { 0.f, 0.f, -tilt_at(lean) };

    CCameraBase* eye = cam_FirstEye();
    // Whoever has rolled looks before himself when he is on his feet again.
    if (eye_rolls)
        eye->pitch = Damp::follow(eye->pitch, 0.f, Damp::left(g_player_fall_roll->looks_level_in, dt));
    eye->Update(point, dangle);
    eye->pose.fov = fFOV;
    if (eye_rolls)
        roll_view(eye->pose, *roll);
    else if (eye_acts)
        LookByAct(*act, fFOV, dt);
    if (meets_things)
        PlaceEye(xform, CurrentHeight, late);

    CCameraBase* C = cam_Active();
    if (C != eye)
    {
        C->Update(eye->pose.position, dangle);
        C->pose.fov = fFOV;
    }

    const Fvector forward = eye->pose.forward();
    fCurAVelocity = vPrevCamDir.sub(forward).magnitude() / Device.fTimeDelta;
    vPrevCamDir = forward;

    if (current)
        see_through(*C);
}

CameraRig& CActor::Cameras() { return Level().Cameras(); }

void CActor::see_through(const CCameraBase& camera)
{
    const bool eyes = sitting() || &camera == cam_FirstEye();
    Cameras().update(camera, eyes ? ViewOf::PlayersEyes : ViewOf::PlayerFromOutside);
}

// shot effector stuff
void CActor::update_camera(CCameraShotEffector* effector)
{
    if (!effector)
        return;

    CCameraBase* pACam = sitting() ? &sitting().seat()->camera() : cam_FirstEye();
    if (!pACam)
        return;

    if (pACam->bClampPitch)
    {
        while (pACam->pitch < pACam->lim_pitch[0])
            pACam->pitch += PI_MUL_2;
        while (pACam->pitch > pACam->lim_pitch[1])
            pACam->pitch -= PI_MUL_2;
    }

    effector->ChangeHP(&(pACam->pitch), &(pACam->yaw));

    if (pACam->bClampYaw)
        clamp(pACam->yaw, pACam->lim_yaw[0], pACam->lim_yaw[1]);
    if (pACam->bClampPitch)
        clamp(pACam->pitch, pACam->lim_pitch[0], pACam->lim_pitch[1]);

    if (effector && !effector->IsActive())
    {
        Cameras().RemoveCamEffector(eCEShot);
    }
}
