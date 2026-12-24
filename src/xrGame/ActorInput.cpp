#include "StdAfx.h"
#include "da_gamepad_feedback.h"
#include "Actor.h"
#include "Torch.h"
#include "trade.h"
#include "xrEngine/CameraBase.h"

#ifdef DEBUG
#include "PHDebug.h"
#endif

#include "Hit.h"
#include "PHDestroyable.h"
#include "Car.h"
#include "GameUI.h"
#include "Inventory.h"
#include "Level.h"
#include "game_cl_base.h"
#include "xrEngine/xr_level_controller.h"
#include "ActorCondition.h"
#include "actor_input_handler.h"
#include "xrUICore/Static/UIStatic.h"
#include "ui/UIActorMenu.h"
#include "ui/UIDragDropReferenceList.h"
#include "CharacterPhysicsSupport.h"
#include "InventoryBox.h"
#include "player_hud.h"
#include "xrEngine/xr_input.h"
#include "flare.h"
#include "CustomDetector.h"
#include "clsid_game.h"
#include "HUDManager.h"
#include "HudItem.h"
#include "Weapon.h"
#include "GamePersistent.h"
#include "xrScriptEngine/script_engine.hpp"

namespace
{
CTorch* FindNightVisionDevice(const CActor& actor)
{
    constexpr u16 preferredSlots[]{NVD_SLOT, TORCH_SLOT};
    for (const u16 slot : preferredSlots)
    {
        CTorch* device = smart_cast<CTorch*>(actor.inventory().ItemFromSlot(slot));
        if (device && device->NightVisionEnabled())
            return device;
    }

    for (CAttachableItem* item : actor.attached_objects())
    {
        CTorch* device = smart_cast<CTorch*>(item);
        if (device && device->NightVisionEnabled())
            return device;
    }

    return nullptr;
}
}

bool g_bAutoClearCrouch = true;

bool CActor::Heeds(EGameActions action)
{
    return g_Alive() && !IsTalking() && !GamePersistent().GetHudTuner().is_active() &&
        (!m_input_external_handler || m_input_external_handler->authorized(action)) &&
        (!m_fall_roll.active || FallRollAllowsCommand(action));
}

void CActor::IR_OnKeyboardPress(int cmd) { PressAction(static_cast<EGameActions>(cmd), 1.f); }
void CActor::IR_OnKeyboardHold(int cmd) { HoldAction(static_cast<EGameActions>(cmd), 1.f); }

void CActor::IR_OnControllerPress(int cmd, const ControllerAxisState& state)
{
    const EGameActions action = static_cast<EGameActions>(cmd);
    if (!HoldStick(action, state))
        PressAction(action, state.magnitude);
}

void CActor::IR_OnControllerHold(int cmd, const ControllerAxisState& state)
{
    const EGameActions action = static_cast<EGameActions>(cmd);
    if (!HoldStick(action, state))
        HoldAction(action, state.magnitude);
}

void CActor::PressAction(EGameActions action, float depth)
{
    if (!Heeds(action) || load_screen_renderer.IsActive())
        return;

    if (action == kWPN_FIRE && inventory().ActiveItem())
    {
        const u16 slot = inventory().GetActiveSlot();
        if (slot == INV_SLOT_3 || slot == INV_SLOT_2)
            mstate_wishful &= ~mcSprint;
    }

    if (m_holder && action != kUSE)
    {
        m_command.Press(action, depth);
        if (m_holder->allowWeapon())
            inventory().Action(static_cast<u16>(action), CMD_START);
        return;
    }
    if (inventory().Action(static_cast<u16>(action), CMD_START))
        return;

    // Who flies without a body neither walks nor changes what he carries.
    if (psActorFlags.test(AF_NO_CLIP))
    {
        constexpr EGameActions in_flight[]{ kCAM_1, kCAM_2, kCAM_3, kNIGHT_VISION, kTORCH, kDETECTOR, kUSE };
        if (std::ranges::find(in_flight, action) == std::end(in_flight))
            return;
    }

    m_command.Press(action, depth);
    bool quickSlot = false;
    switch (action)
    {
    case kSPRINT_TOGGLE:
        // Nobody sprints in a crouch: for a gamepad, which has no button to spare, it is the lower crouch. With the
        // sights up the button holds the breath.
        if ((mstate_wishful & mcCrouch) && !IsZoomAimingMode() && pInput->IsCurrentInputTypeController())
            m_gamepad_low_crouch = !m_gamepad_low_crouch;
        else
            mstate_wishful ^= mcSprint;
        break;
    case kCROUCH_TOGGLE:
    case kCROUCH:
    {
        if (psActorFlags.test(AF_CROUCH_TOGGLE) || action == kCROUCH_TOGGLE)
            g_bAutoClearCrouch = !g_bAutoClearCrouch;
        if (!g_bAutoClearCrouch)
            mstate_wishful ^= mcCrouch;
    }
    break;

    case kCAM_1: cam_Set(eacFirstEye); break;
    case kCAM_2: cam_Set(eacLookAt); break;
    case kCAM_3: cam_Set(eacFreeLook); break;
    case kNIGHT_VISION:
    {
        luabind::functor<void> scriptedNightVision;
        // Dead Air handles this action in its raw-key callback before actor input.
        if (!GEnv.ScriptEngine->functor("itms_manager.on_key_press", scriptedNightVision))
            SwitchNightVision();
        break;
    }
    case kTORCH:
    {
        luabind::functor<void> scriptedTorch;
        // Dead Air switches its lamps in the same raw-key callback. Toggling here too undid what it had just turned on.
        if (!GEnv.ScriptEngine->functor("itms_manager.on_key_press", scriptedTorch))
            SwitchTorch();
        break;
    }

    case kDETECTOR:
    {
        PIItem det_active = inventory().ItemFromSlot(DETECTOR_SLOT);
        if (det_active)
        {
            CCustomDetector* det = smart_cast<CCustomDetector*>(det_active);
            det->ToggleDetector(!!g_player_hud->attached_item(0));
            return;
        }
    }
    break;
    case kUSE: ActorUse(); break;
    case kWPN_FIRE: ActorCarry(); break;
    case kDROP:
        b_DropActivated = TRUE;
        f_DropPower = 0;
        break;
    case kNEXT_SLOT: { OnNextWeaponSlot();
    }
    break;
    case kPREV_SLOT: { OnPrevWeaponSlot();
    }
    break;

    case kQUICK_USE_1:
    case kQUICK_USE_2:
    case kQUICK_USE_3:
    case kQUICK_USE_4:
        quickSlot = true;
        [[fallthrough]];
    case kUSE_BANDAGE:
    case kUSE_MEDKIT:
    {
        PIItem itm = nullptr;
        if (quickSlot)
        {
            if (!CurrentGameUI()->GetActorMenu().m_pQuickSlot)
                break;
            const shared_str& item_name = g_quick_use_slots[action - kQUICK_USE_1];
            if (item_name.size())
                itm = inventory().GetQuick(item_name);
        }
        else
            itm = inventory().item((action == kUSE_BANDAGE) ? CLSID_IITEM_BANDAGE : CLSID_IITEM_MEDKIT);

        if (itm)
        {
            inventory().Eat(itm);

            const bool compat = false;
            StaticDrawableWrapper* _s = CurrentGameUI()->AddCustomStatic("item_used", true, compat ? 3.0f : -1.0f);

            string1024 str;
            strconcat(sizeof(str), str, StringTable().translate("st_item_used").c_str(), ": ", itm->NameItem());
            _s->wnd()->SetText(str);
            if (quickSlot)
                CurrentGameUI()->GetActorMenu().m_pQuickSlot->ReloadReferences(this);
        }
    }
    break;
    }
}

void CActor::IR_OnMouseWheel(float x, float y)
{
    if (fis_zero(y) || GamePersistent().GetHudTuner().is_active())
        return;
    if (m_fall_roll.active)
        return;

    if (inventory().Action((y > 0) ? (u16)kWPN_ZOOM_INC : (u16)kWPN_ZOOM_DEC, CMD_START))
        return;

    if (y > 0)
        OnNextWeaponSlot();
    else
        OnPrevWeaponSlot();
}

// Whoever has taken the player's word for a press takes it for the end of it: nothing that keeps a press away stops a
// release.
void CActor::IR_OnKeyboardRelease(int cmd)
{
    m_command.Release(static_cast<EGameActions>(cmd));
    if (!g_Alive())
        return;

    if (cmd == kUSE && !psActorFlags.test(AF_MULTI_ITEM_PICKUP))
        m_bPickupMode = false;

    if (inventory().Action(static_cast<u16>(cmd), CMD_STOP) || m_holder)
        return;

    switch (cmd)
    {
    case kDROP:
        if (b_DropActivated)
            g_PerformDrop();
        break;
    case kCROUCH:
        if (!psActorFlags.test(AF_CROUCH_TOGGLE))
            g_bAutoClearCrouch = true;
        break;
    }
}

void CActor::HoldAction(EGameActions action, float depth)
{
    if (!Heeds(action))
        return;

    if (m_holder)
    {
        m_command.Hold(action, depth);
        return;
    }

    if (psActorFlags.test(AF_NO_CLIP))
    {
        switch (action)
        {
        case kFWD: Fly({ 0.f, 0.f, 1.f }); return;
        case kBACK: Fly({ 0.f, 0.f, -1.f }); return;
        case kL_STRAFE: Fly({ -1.f, 0.f, 0.f }); return;
        case kR_STRAFE: Fly({ 1.f, 0.f, 0.f }); return;
        case kJUMP: Fly({ 0.f, 1.f, 0.f }); return;
        case kCROUCH: Fly({ 0.f, -1.f, 0.f }); return;
        }
    }

    switch (action)
    {
    case kUP:
    case kDOWN: cam_Active()->Move(action == kUP ? kDOWN : kUP, 0, GetLookFactor()); break;
    case kCAM_ZOOM_IN:
    case kCAM_ZOOM_OUT: cam_Active()->Move(action); break;
    case kLEFT:
    case kRIGHT:
        if (eacFreeLook != cam_active)
            cam_Active()->Move(action, 0, GetLookFactor());
        break;
    default: m_command.Hold(action, depth); break;
    }
}

bool CActor::HoldStick(EGameActions action, const ControllerAxisState& stick)
{
    switch (action)
    {
    case kLOOK_AROUND:
    {
        // a tumbling player looks around all the same
        if (IsTalking() || GamePersistent().GetHudTuner().is_active() ||
            (m_input_external_handler && !m_input_external_handler->authorized(action)))
            return true;
        Fvector2 turn = m_gamepad_look.Turn(stick, IsZoomAimingMode(), LookZoom());
        turn.mul(m_aim_assist.LookScale());
        m_look_push = stick.magnitude;
        TurnView(turn.x, turn.y);
        return true;
    }
    case kMOVE_AROUND:
        if (!Heeds(action))
            return true;
        m_walk_push = stick.magnitude;
        if (!m_holder && psActorFlags.test(AF_NO_CLIP))
            Fly({ stick.x, 0.f, -stick.y });
        else
            m_command.Walk(stick);
        return true;
    default: return false;
    }
}

void CActor::TurnView(float right, float down)
{
    if (PIItem item = inventory().ActiveItem(); item && item->cast_hud_item())
        item->cast_hud_item()->ResetSubStateTime();

    if (m_holder)
    {
        m_command.Look(right, down);
        return;
    }

    // Mid-roll the view keeps its yaw at a quarter of the sensitivity - steering a tumble is
    // hard - and no pitch at all: the turn belongs to the roll effector.
    if (m_fall_roll.active)
    {
        right *= m_fall_roll.yaw_sens;
        down = 0.f;
    }
    CCameraBase* camera = cam_Active();
    if (!fis_zero(right))
        camera->Move(right < 0.f ? kLEFT : kRIGHT, _abs(right));
    if (!fis_zero(down))
        camera->Move(down < 0.f ? kDOWN : kUP, _abs(down));
}

float CActor::LookZoom()
{
    // what is in the hands weighs on the view of whoever stands on his feet
    return m_holder ? m_holder->Camera()->f_fov / g_fov : cam_Active()->f_fov / g_fov / GetLookFactor();
}

void CActor::IR_OnMouseMove(float dx, float dy)
{
    if (GamePersistent().GetHudTuner().is_active())
        return;

    const float scale = LookZoom() * psMouseSens * psMouseSensScale / 50.f;
    TurnView(dx * scale, (psMouseInvert.test(1) ? -dy : dy) * scale * 3.f / 4.f);
}

void CActor::IR_OnControllerAttitudeChange(Fvector change)
{
    if (psGamepadGyro == GyroOff || (psGamepadGyro == GyroAiming && !IsZoomAimingMode()))
        return;

    const Fvector2 turn = GamepadGyroTurn(change, LookZoom());
    TurnView(turn.x, turn.y);
}

u32 CActor::GetWishfulBodyState() const
{
    return mstate_wishful | m_command.BodyWish(mstate_wishful, !psActorFlags.test(AF_CROUCH_TOGGLE));
}

void CActor::ForgetMovement()
{
    m_command = {};
    mstate_wishful = 0;
}

void CActor::EndMovement()
{
    ForgetMovement();
    if (mstate_real & mcClimb)
    {
        cam_UnsetLadder();
        SetWeaponHideState(INV_STATE_LADDER, false);
    }
    // A crouched body has a lower box, and stands up from the crouch once it is on its feet again.
    mstate_real &= mcCrouch;
    g_player_hud->OnMovementChanged(static_cast<EMoveCommand>(0));
}

// Of the speed of the gait the player is in.
float CActor::GamepadPace() const
{
    const float push = m_command.Stick().magnitude;
    if (push <= EPS || (mstate_real & mcSprint))
        return 1.f;
    if (mstate_real & (mcCrouch | mcClimb))
        return clampr(push * 1.1f, 0.3f, 1.f);
    if (push < 0.5f)
        return clampr(push * 2.f, 0.4f, 1.f);
    if (!isActorAccelerated(mstate_real, IsZoomAimingMode()))
        return 1.f;
    const float walk = m_fRunFactor > EPS ? clampr(1.f / m_fRunFactor, 0.3f, 1.f) : 1.f;
    return std::lerp(walk, 1.f, clampr((push - 0.5f) / 0.45f, 0.f, 1.f));
}

void CActor::UpdateGamepad(float dt)
{
    GamepadFeel::Update(*this);
    const float look = std::exchange(m_look_push, 0.f), walk = std::exchange(m_walk_push, 0.f);
    if (!g_Alive() || m_holder || !pInput->IsCurrentInputTypeController())
    {
        m_aim_assist.Reset();
        return;
    }
    const Fvector2 turn = m_aim_assist.Update(*this, look, walk, dt);
    if (!fis_zero(turn.x) || !fis_zero(turn.y))
        TurnView(turn.x, turn.y);
}

// A seat is taken when the player has none, and left when he has one.
bool CActor::use_Holder(CHolderCustom* holder)
{
    const bool leaves = m_holder;
    CHolderCustom* seat = leaves ? nullptr : holder;
    const bool used = smart_cast<CCar*>(leaves ? m_holder : holder) ? use_Vehicle(seat) : use_HolderEx(seat, false);

    if (used && !leaves)
    {
        if (CTorch* torch = smart_cast<CTorch*>(CAttachmentOwner::attachedItem(CLSID_DEVICE_TORCH)))
            torch->Switch(false);
    }

    if (CHudItem* item = smart_cast<CHudItem*>(inventory().ActiveItem()))
        item->OnAnimationEnd(item->GetState());

    return used;
}

void CActor::ActorUse()
{
    if (m_holder)
    {
        CGameObject* GO = smart_cast<CGameObject*>(m_holder);
        NET_Packet P;
        CGameObject::u_EventGen(P, GEG_PLAYER_DETACH_HOLDER, ID());
        P.w_u16(GO->ID());
        CGameObject::u_EventSend(P);
        return;
    }

    if (!psActorFlags.test(AF_MULTI_ITEM_PICKUP))
        m_bPickupMode = true;

    CPHMovementControl* movement = character_physics_support()->movement();
    if (movement->PHCapture())
    {
        movement->PHReleaseObject();
        return;
    }

    if (Level().IR_GetKeyState(SDL_SCANCODE_LSHIFT))
    {
        const collide::rq_result& rayQuery = HUD().GetCurrentRayQuery();
        CPhysicsShellHolder* object = smart_cast<CPhysicsShellHolder*>(rayQuery.O);
        bool canCapture = object && object->ActorCanCapture() && object->m_pPhysicsShell &&
            object->m_pPhysicsShell->isActive();
        if (canCapture)
        {
            const u16 elementCount = object->m_pPhysicsShell->get_ElementsNumber();
            for (u16 index = 0; index < elementCount; ++index)
            {
                if (object->m_pPhysicsShell->get_ElementByStoreOrder(index)->isFixed())
                {
                    canCapture = false;
                    break;
                }
            }
        }

        // Dragging and opening corpse UI in one use action leaves the corpse owned by two systems.
        if (canCapture)
        {
            movement->PHCaptureObject(object, static_cast<u16>(rayQuery.element));
            return;
        }
    }

    if (m_pUsableObject && m_pObjectWeLookingAt && !m_pObjectWeLookingAt->cast_inventory_item())
    {
        m_pUsableObject->use(this);
    }

    if (m_pInvBoxWeLookingAt && m_pInvBoxWeLookingAt->nonscript_usable())
    {
        CGameUI* gameUi = CurrentGameUI();
        if (gameUi) // single
        {
            if (!m_pInvBoxWeLookingAt->closed())
            {
                gameUi->StartCarBody(this, m_pInvBoxWeLookingAt);
            }
        }
        return;
    }

    if (!m_pUsableObject || m_pUsableObject->nonscript_usable())
    {
        if (m_pPersonWeLookingAt)
        {
            CEntityAlive* pEntityAliveWeLookingAt = smart_cast<CEntityAlive*>(m_pPersonWeLookingAt);

            VERIFY(pEntityAliveWeLookingAt);

            if (pEntityAliveWeLookingAt->g_Alive())
            {
                TryToTalk();
            }
            else
            {
                //только если находимся в режиме single
                CGameUI* gameUi = CurrentGameUI();
                if (gameUi)
                {
                    if (!m_pPersonWeLookingAt->deadbody_closed_status())
                    {
                        if (pEntityAliveWeLookingAt->AlreadyDie() &&
                            pEntityAliveWeLookingAt->GetLevelDeathTime() + 3000 < Device.dwTimeGlobal)
                            // 99.9% dead
                            gameUi->StartCarBody(this, m_pPersonWeLookingAt);
                    }
                }
            }
        }

        if (!Level().IR_GetKeyState(SDL_SCANCODE_LSHIFT))
        {
            const collide::rq_result& rayQuery = HUD().GetCurrentRayQuery();
            CPhysicsShellHolder* object = smart_cast<CPhysicsShellHolder*>(rayQuery.O);
            if (object && smart_cast<CHolderCustom*>(object))
            {
                NET_Packet P;
                CGameObject::u_EventGen(P, GEG_PLAYER_ATTACH_HOLDER, ID());
                P.w_u16(object->ID());
                CGameObject::u_EventSend(P);
                return;
            }
        }
    }
}

void CActor::ActorCarry()
{
    CPHMovementControl* movement = character_physics_support()->movement();
    if (movement->PHCapture())
    {
        movement->PHReleaseObject();
        return;
    }

    if (CInventoryItem* activeItem = inventory().ActiveItem())
    {
        CHudItem* hudItem = smart_cast<CHudItem*>(activeItem);
        if (hudItem && !hudItem->IsHidden())
            return;
    }

    if (CInventoryItem* detector = inventory().ItemFromSlot(DETECTOR_SLOT))
    {
        CHudItem* hudItem = smart_cast<CHudItem*>(detector);
        if (hudItem && !hudItem->IsHidden())
            return;
    }

    if (m_pUsableObject && !m_pUsableObject->nonscript_usable())
        return;

    const collide::rq_result& rayQuery = HUD().GetCurrentRayQuery();
    CPhysicsShellHolder* object = smart_cast<CPhysicsShellHolder*>(rayQuery.O);
    if (!object || !object->ActorCanCapture() || !object->m_pPhysicsShell || !object->m_pPhysicsShell->isActive())
        return;

    const u16 elementCount = object->m_pPhysicsShell->get_ElementsNumber();
    for (u16 index = 0; index < elementCount; ++index)
    {
        if (object->m_pPhysicsShell->get_ElementByStoreOrder(index)->isFixed())
            return;
    }

    movement->PHCaptureObject(object, static_cast<u16>(rayQuery.element));
}

BOOL CActor::HUDview() const
{
    return IsFocused() && (cam_active == eacFirstEye) &&
        ((!m_holder) || (m_holder && m_holder->allowWeapon() && m_holder->HUDView()));
}

struct WeaponSlotBinding
{
    u16 slot;
    int action;
};

static constexpr WeaponSlotBinding SlotsToCheck[] = {
    {INV_SLOT_2, kWPN_2},
    {INV_SLOT_3, kWPN_3},
    {SIDEARM_SLOT, kWPN_5},
    {KNIFE_SLOT, kWPN_1},
    {GRENADE_SLOT, kWPN_4},
    {BINOCULAR_SLOT, kWPN_7},
};

void CActor::OnNextWeaponSlot()
{
    u32 ActiveSlot = inventory().GetActiveSlot();
    if (ActiveSlot == NO_ACTIVE_SLOT)
        ActiveSlot = inventory().GetPrevActiveSlot();

    if (ActiveSlot == NO_ACTIVE_SLOT)
        ActiveSlot = KNIFE_SLOT;

    constexpr u32 NumSlotsToCheck = static_cast<u32>(std::size(SlotsToCheck));

    u32 CurSlot = 0;
    for (; CurSlot < NumSlotsToCheck; CurSlot++)
    {
        if (SlotsToCheck[CurSlot].slot == ActiveSlot)
            break;
    };

    if (CurSlot >= NumSlotsToCheck)
        return;

    for (u32 i = CurSlot + 1; i < NumSlotsToCheck; i++)
    {
        if (inventory().ItemFromSlot(SlotsToCheck[i].slot))
        {
            IR_OnKeyboardPress(SlotsToCheck[i].action);
            return;
        }
    }
};

void CActor::OnPrevWeaponSlot()
{
    u32 ActiveSlot = inventory().GetActiveSlot();
    if (ActiveSlot == NO_ACTIVE_SLOT)
        ActiveSlot = inventory().GetPrevActiveSlot();

    if (ActiveSlot == NO_ACTIVE_SLOT)
        ActiveSlot = KNIFE_SLOT;

    constexpr u32 NumSlotsToCheck = static_cast<u32>(std::size(SlotsToCheck));
    u32 CurSlot = 0;

    for (; CurSlot < NumSlotsToCheck; CurSlot++)
    {
        if (SlotsToCheck[CurSlot].slot == ActiveSlot)
            break;
    };

    if (CurSlot >= NumSlotsToCheck)
        CurSlot = NumSlotsToCheck - 1; // last in row

    for (s32 i = static_cast<s32>(CurSlot) - 1; i >= 0; --i)
    {
        if (inventory().ItemFromSlot(SlotsToCheck[i].slot))
        {
            IR_OnKeyboardPress(SlotsToCheck[i].action);
            return;
        }
    }
};

float CActor::GetLookFactor()
{
    if (m_input_external_handler)
        return m_input_external_handler->mouse_scale_factor();

    return 1.0f;
}

void CActor::set_input_external_handler(CActorInputHandler* handler)
{
    if (handler)
    {
        ForgetMovement();
        IR_OnKeyboardRelease(kWPN_FIRE);
    }

    // set handler
    m_input_external_handler = handler;
}

void CActor::SwitchNightVision()
{
    CWeapon* wpn1 = smart_cast<CWeapon*>(inventory().ItemFromSlot(INV_SLOT_2));
    CWeapon* wpn2 = smart_cast<CWeapon*>(inventory().ItemFromSlot(INV_SLOT_3));

    if ((wpn1 && wpn1->IsZoomed()) || (wpn2 && wpn2->IsZoomed()))
        return;

    if (CTorch* device = FindNightVisionDevice(*this))
        device->SwitchNightVision();
}

void CActor::SwitchNightVision(bool visionOn, bool useSounds)
{
    if (CTorch* device = FindNightVisionDevice(*this))
        device->SwitchNightVision(visionOn, useSounds);
}

void CActor::RestoreNightVision()
{
    if (CTorch* device = FindNightVisionDevice(*this))
    {
        device->SwitchNightVision(true, false);
        if (CNightVisionEffector* nightVision = device->GetNightVision(); nightVision && nightVision->IsActive())
            nightVision->PlaySounds(CNightVisionEffector::eIdleSound);
    }
}

bool CActor::GetNightVisionStatus() const
{
    const CTorch* device = FindNightVisionDevice(*this);
    return device && device->GetNightVisionStatus();
}

void CActor::SwitchTorch()
{
    xr_vector<CAttachableItem*> const& all = CAttachmentOwner::attached_objects();
    xr_vector<CAttachableItem*>::const_iterator it = all.begin();
    xr_vector<CAttachableItem*>::const_iterator it_e = all.end();
    for (; it != it_e; ++it)
    {
        CTorch* torch = smart_cast<CTorch*>(*it);
        if (torch)
        {
            torch->Switch();
            return;
        }
    }
}

void CActor::Fly(const Fvector& way)
{
    float speed = 6.f; // metres a second
    if (pInput->iGetAsyncKeyState(SDL_SCANCODE_LSHIFT))
        speed *= 0.25f;
    else if (pInput->iGetAsyncKeyState(SDL_SCANCODE_LALT))
        speed *= 4.f;

    Fmatrix heading;
    heading.rotateY(-cam_Active()->GetWorldYaw());
    Fvector step = way;
    heading.transform_dir(step);
    // in a pause as well, where the game's own time stands
    Position().mad(step, speed * Device.fTimeDeltaUnscaled);
    character_physics_support()->movement()->SetPosition(Position());
}
