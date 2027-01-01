#include "StdAfx.h"
#include "player/Actor.h"
#include "item/Artefact.h"
#include "item/Inventory.h"
#include "object/Level.h"
#include "xrEngine/xr_level_controller.h"

#include "object/seats/Seat.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "base/game_event.h"
#include "object/GameObject.h"
#include "item/inventory_item.h"
#include "item/InventoryOwner.h"
#include "item/HandsDirector.h"
#include "item/HandsHold.h"
#include "player/PlayerData.h"
#include "player/PlayerMovement.h"
#include "object/seats/SeatOccupant.h"
#include "xrEngine/Feel_Touch.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"
#include "base/inventory_space.h"
#include "base/xrMessages.h"

//.#include "ui/uiinventoryWnd.h"

void CActor::OnEvent(const GameEvent& event)
{
    inherited::OnEvent(event);
    CInventoryOwner::OnEvent(event);

    switch (event.type)
    {
    case GE_TRADE_BUY:
    case GE_OWNERSHIP_TAKE:
    {
        const u16 id = event.as<GameEvent::Object>().id;
        IGameObject* Obj = Level().Objects.net_Find(id);

        VERIFY2(Obj, make_string("GE_OWNERSHIP_TAKE: Object not found. object_id = [%d]", id).c_str());
        if (!Obj)
        {
            Msg("! GE_OWNERSHIP_TAKE: Object not found. object_id = [%d]", id);
            break;
        }

        CGameObject* _GO = smart_cast<CGameObject*>(Obj);

        if (inventory().CanTakeItem(smart_cast<CInventoryItem*>(_GO)))
        {
            Obj->H_SetParent(smart_cast<IGameObject*>(this));

            inventory().Take(_GO, true, true);
        }
        else
        {
            Level().Post({ GE_OWNERSHIP_REJECT, ID(), GameEvent::Release{ Obj->ID() } });
        }
    }
    break;
    case GE_TRADE_SELL:
    case GE_OWNERSHIP_REJECT:
    {
        const auto& [id, just_before_destroy, position] = event.as<GameEvent::Release>();
        IGameObject* Obj = Level().Objects.net_Find(id);

        VERIFY2(Obj, make_string("GE_OWNERSHIP_REJECT: Object not found, id = %d", id).c_str());
        if (!Obj)
        {
            Msg("! GE_OWNERSHIP_REJECT: Object not found, id = %d", id);
            break;
        }

        bool dont_create_shell = (event.type == GE_TRADE_SELL) || just_before_destroy;
        Obj->SetTmpPreDestroy(just_before_destroy);

        CGameObject* GO = smart_cast<CGameObject*>(Obj);

        VERIFY(GO->H_Parent());
        if (!GO->H_Parent())
        {
            Msg("! ERROR: Actor [%d][%s] tries to reject item [%d][%s] that has no parent", ID(), Name(), GO->ID(),
                GO->cNameSect().c_str());
            break;
        }

        VERIFY2(GO->H_Parent()->ID() == ID(), make_string("actor [%d][%s] tries to drop not own object [%d][%s]", ID(),
                                                  Name(), GO->ID(), GO->cNameSect().c_str())
                                                  .c_str());

        if (GO->H_Parent()->ID() != ID())
        {
            CActor* real_parent = smart_cast<CActor*>(GO->H_Parent());
            Msg("! ERROR: Actor [%d][%s] tries to drop not own item [%d][%s], his parent is [%d][%s]", ID(), Name(),
                GO->ID(), GO->cNameSect().c_str(), real_parent->ID(), real_parent->Name());
            break;
        }

        if (!Obj->getDestroy() && inventory().DropItem(GO, just_before_destroy, dont_create_shell))
        {
            Level().m_feel_deny.feel_touch_deny(Obj, g_player->touch_rest_dropped);

            if (position)
                GO->MoveTo(*position);
        }
    }
    break;
    case GE_INV_ACTION:
    {
        const auto& [cmd, flags, zoom_seed, shot_seed] = event.as<GameEvent::Action>();
        if (flags & CMD_START)
        {
            if (cmd == kWPN_ZOOM)
                SetZoomRndSeed(zoom_seed);
            if (cmd == kWPN_FIRE)
                SetShotRndSeed(shot_seed);
            IR_OnKeyboardPress(cmd);
        }
        else
            IR_OnKeyboardRelease(cmd);
    }
    break;
    case GEG_PLAYER_ITEM2SLOT:
    case GEG_PLAYER_ITEM2BELT:
    case GEG_PLAYER_ITEM2RUCK:
    case GEG_PLAYER_ITEM_EAT:
    case GEG_PLAYER_ACTIVATEARTEFACT:
    {
        const auto* const to_slot = std::get_if<GameEvent::ItemToSlot>(&event.payload);
        const u16 id = to_slot ? to_slot->item : event.as<GameEvent::Object>().id;
        IGameObject* Obj = Level().Objects.net_Find(id);

        VERIFY2(Obj, make_string("GEG_PLAYER_ITEM_EAT(use): Object not found. object_id = [%d]", id).c_str());
        if (!Obj)
        {
            break;
        }

        //			R_ASSERT2( !Obj->getDestroy(), make_string("GEG_PLAYER_ITEM_EAT(use): Object is destroying. object_id
        //=
        //[%d]", id).c_str() );
        VERIFY2(!Obj->getDestroy(),
            make_string("GEG_PLAYER_ITEM_EAT(use): Object is destroying. object_id = [%d]", id).c_str());
        if (Obj->getDestroy())
        {
            //				Msg                                ( "! GEG_PLAYER_ITEM_EAT(use): Object is destroying.
            //object_id
            //= [%d]", id );
            break;
        }

        if (event.type == GEG_PLAYER_ACTIVATEARTEFACT)
        {
            CArtefact* pArtefact = smart_cast<CArtefact*>(Obj);
            //			R_ASSERT2( pArtefact, make_string("GEG_PLAYER_ACTIVATEARTEFACT: Artefact not found. artefact_id
            //=
            //[%d]", id).c_str() );
            VERIFY2(pArtefact,
                make_string("GEG_PLAYER_ACTIVATEARTEFACT: Artefact not found. artefact_id = [%d]", id).c_str());
            if (!pArtefact)
            {
                Msg("! GEG_PLAYER_ACTIVATEARTEFACT: Artefact not found. artefact_id = [%d]", id);
                break; // 1
            }

            pArtefact->ActivateArtefact();
            break; // 1
        }

        PIItem iitem = smart_cast<CInventoryItem*>(Obj);
        R_ASSERT(iitem);

        // Only what the actor carries. A script putting back an item that meanwhile went elsewhere (the arena takes
        // its weapon back as it teleports the winner, mid-climb) left a slot holding an item of no inventory, and the
        // weapon panel read through it.
        if ((event.type == GEG_PLAYER_ITEM2SLOT || event.type == GEG_PLAYER_ITEM2BELT ||
                event.type == GEG_PLAYER_ITEM2RUCK) &&
            Obj->H_Parent() != this)
        {
            Msg("! actor: [%s] is not carried by the actor, not moved", Obj->cName().c_str());
            break;
        }

        switch (event.type)
        {
        case GEG_PLAYER_ITEM2SLOT:
            inventory().Slot(to_slot->slot, iitem);
            break; // 2
        case GEG_PLAYER_ITEM2BELT:
            inventory().Belt(iitem);
            break; // 2
        case GEG_PLAYER_ITEM2RUCK:
            inventory().Ruck(iitem);
            break; // 2
        case GEG_PLAYER_ITEM_EAT:
            inventory().Eat(iitem);
            break; // 2
        } // switch
    }
    break; // 1
    case GEG_PLAYER_ACTIVATE_SLOT: inventory().Activate(event.as<GameEvent::Slot>().slot); break;

    case GEG_PLAYER_DISABLE_SPRINT:
    {
        m_block_sprint_counter = m_block_sprint_counter + event.as<GameEvent::SprintBlock>().change;
        Msg("m_block_sprint_counter=%d", m_block_sprint_counter);
        if (m_block_sprint_counter > 0)
            m_movement.StopSprint();
    }
    break;

    case GEG_PLAYER_WEAPON_HIDE_STATE:
    {
        const auto& block = event.as<GameEvent::SlotsBlock>();
        if (block.blocked)
            player_hands()->ask({.owner = hands::Owner::Script, .hands = hands::None, .slots = block.slots});
        else
            player_hands()->open_slots(hands::Owner::Script, block.slots);
    }
    break;
    case GEG_PLAYER_ATTACH_HOLDER:
    {
        const u16 id = event.as<GameEvent::Object>().id;
        IGameObject* O = Level().Objects.net_Find(id);
        if (!O)
        {
            Msg("! Error: No object to attach holder [%d]", id);
            break;
        }
        const CGameObject* const object = smart_cast<CGameObject*>(O);
        if (Parts::Seats* const seats = object ? object->part<Parts::Seats>() : nullptr; seats && !sitting())
            UseSeats(*seats);
    }
    break;
    case GEG_PLAYER_DETACH_HOLDER:
    {
        // He may have left it, or gone over to another, since he asked.
        const Seat* const seat = sitting().seat();
        if (seat && seat->object().ID() == event.as<GameEvent::Object>().id)
            LeaveSeat();
    }
    break;
    }
}

void CActor::MoveActor(Fvector NewPos, Fvector NewDir)
{
    Fmatrix M = XFORM();
    M.translate(NewPos);
    r_model_yaw = NewDir.y;
    r_torso.yaw = NewDir.y;
    r_torso.pitch = -NewDir.x;
    unaffected_r_torso.yaw = r_torso.yaw;
    unaffected_r_torso.pitch = r_torso.pitch;
    unaffected_r_torso.roll = 0; // r_torso.roll;

    r_torso_tgt_roll = 0;
    RenewLookTurns();
    cam_Active()->Set(-unaffected_r_torso.yaw, unaffected_r_torso.pitch, unaffected_r_torso.roll);
    ForceTransform(M);
}
