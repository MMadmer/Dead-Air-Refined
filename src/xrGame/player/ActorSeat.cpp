// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"

#include "player/Actor.h"
#include "object/CharacterPhysicsSupport.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "item/HudItem.h"
#include "item/Inventory.h"
#include "object/Level.h"
#include "item/Torch.h"
#include "base/actor_anim_defs.h"
#include "xrEngine/game_object_space.h"
#include "object/script_game_object.h"
#include "object/seats/Seat.h"
#include "xrEngine/CameraBase.h"
#include "xrEngine/StringTable/StringTable.h"
#include "xrScriptEngine/script_callback_ex.h"
#include "xrUICore/Static/UIStatic.h"
#include "item/attachment_owner.h"
#include "item/CameraEffector.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "item/InventoryOwner.h"
#include "item/HandsDirector.h"
#include "item/HandsHold.h"
#include "object/Screen.h"
#include "object/seats/SeatDef.h"
#include "object/seats/SeatOccupant.h"
#include "player/step_manager.h"
#include "xrEngine/IGame_Level.h"
#include "base/alife_space.h"
#include "base/clsid_game.h"

// The player in a seat of an object. What he sits on is not known here: the seat and its host have it all.

namespace
{
SeatLook look_of(const CActor& actor)
{
    SeatLook look{Device.vCameraPosition, Device.vCameraDirection, {}};
    actor.Center(look.middle);
    return look;
}
} // namespace

// ---- by the player's hand

void CActor::UseSeats(Parts::Seats& seats)
{
    const SeatLook look = look_of(*this);
    Seat* const seat = seats.nearest_free(look);
    if (!seats.host().opens(look))
    {
        if (const auto& listener = callback(GameObject::eUseVehicle))
            listener(seats.owner().lua_game_object());
        return;
    }
    if (!seat || sitting().take(*seat, SeatManner::Asked) != SeatAnswer::Done)
        return;

    if (CTorch* const torch = smart_cast<CTorch*>(CAttachmentOwner::attachedItem(CLSID_DEVICE_TORCH)))
        torch->Switch(false);
    FinishHandsState();
}

void CActor::LeaveSeat()
{
    Seat* const seat = sitting().seat();
    if (!seat)
        return;

    xr_vector<Fvector> exits;
    if (!seat->host().lets_out(*seat, look_of(*this), exits))
        return;
    switch (sitting().leave(SeatManner::Asked, exits))
    {
    case SeatAnswer::Done: FinishHandsState(); break;
    case SeatAnswer::NoRoom:
        if (CUIStatic* const notice = screen::notice("item_used", true))
            notice->SetText(StringTable().translate("st_seat_no_room").c_str());
        break;
    case SeatAnswer::Refused: break;
    }
}

void CActor::FinishHandsState()
{
    if (CHudItem* const item = smart_cast<CHudItem*>(inventory().ActiveItem()))
        item->FinishState();
}

// ---- the body

void CActor::sat_down(Seat& seat)
{
    inherited::sat_down(seat);
    EndMovement();
    Cameras().RemoveCamEffector(eCEBobbing);
    if (seat.def().allow_weapon)
        m_seat_hands.give_back();
    else
        m_seat_hands.take({.owner = hands::Owner::Seat});

    CStepManager::on_animation_start(MotionID(), {});
    DeclareLookTurns(seat.def().placed ? LookTurns::Head : LookTurns::Torso);
    seat_pose_changed(seat);
    seat_view_changed(seat);
}

void CActor::got_up(Seat& seat, const Fvector& feet, const Fvector& velocity)
{
    inherited::got_up(seat, feet, velocity);

    // He stands and looks where he looked from the seat.
    const Fvector way = seat.camera().pose.forward();
    const float heading = way.getH(), pitch = -way.getP();
    r_torso.yaw = heading;
    r_torso.pitch = pitch;
    r_torso.roll = 0.f;
    r_torso_tgt_roll = 0.f;
    r_model_yaw = r_model_yaw_dest = heading;
    r_model_yaw_delta = 0.f;
    cam_Active()->Set(-heading, pitch, 0.f);

    ForgetMovement();
    DeclareLookTurns(LookTurns::Torso);
    IKinematicsAnimated* const model = smart_cast<IKinematicsAnimated*>(Visual());
    model->PlayCycle(m_anims->m_normal.legs_idle);
    model->PlayCycle(m_anims->m_normal.m_torso_idle);
    m_current_legs.invalidate();
    m_current_torso.invalidate();

    m_seat_hands.give_back();
}

void CActor::seat_view_changed(Seat& /*seat*/)
{
    if (!character_physics_support()->IsRemoved())
        setVisible(IsBodySeen());
}

bool CActor::IsBodySeen() const
{
    const Seat* const seat = sitting().seat();
    return seat ? seat->def().shown && !(IsFocused() && seat->through_own_eyes()) : !HUDview();
}

// ---- the view

void CActor::LookFromSeat(Seat& seat, const float fov)
{
    seat.look(fov);

    const CameraPose& view = seat.camera().pose;
    r_torso.yaw = view.forward().getH();
    r_torso.pitch = -view.forward().getP();
    r_torso.roll = 0.f;
    if (seat.def().placed)
        r_model_yaw = XFORM().k.getH();
    else
    {
        // He stands by himself and turns with his look.
        const Fvector feet = Position();
        r_model_yaw = r_torso.yaw;
        XFORM().rotateY(-r_model_yaw).translate_over(feet);
    }
    r_model_yaw_dest = r_model_yaw;
    unaffected_r_torso = r_torso;
    RenewLookTurns();

    if (this == Level().CurrentEntity())
        see_through(seat.camera());
}

// ---- a save

// The base save names the vehicle he is in; which of its seats, the vehicle's own record does.
void CActor::SitOnSaved(IGameObject* object)
{
    m_saved_vehicle = ALife::_OBJECT_ID(-1);
    const auto* const seats = smart_cast<CGameObject*>(object)->part<Parts::Seats>();
    if (Seat* const seat = seats && !sitting() ? seats->place_for(ID()) : nullptr)
        sitting().take(*seat, SeatManner::Forced);
}

u16 CActor::SavedVehicle() const
{
    const Seat* const seat = sitting().seat();
    return seat && seat->host().goes_with_player() ? seat->object().ID() : ALife::_OBJECT_ID(-1);
}
