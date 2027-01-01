#include "StdAfx.h"
#include "item/da_gamepad_feedback.h"
#include "player/Actor.h"
#include "item/Torch.h"
#include "xrEngine/CameraBase.h"

#include "object/Interaction.h"
#include "object/seats/Seat.h"
#include "xrPhysics/PhysicsShell.h"
#include "item/Inventory.h"
#include "object/Level.h"
#include "xrEngine/xr_level_controller.h"
#include "xrEngine/AddedActions.h"
#include "player/actor_input_handler.h"
#include "xrUICore/Static/UIStatic.h"
#include "object/CharacterPhysicsSupport.h"
#include "item/InventoryBox.h"
#include "item/player_hud.h"
#include "xrEngine/xr_input.h"
#include "item/CustomDetector.h"
#include "base/clsid_game.h"
#include "item/HudItem.h"
#include "item/Weapon.h"
#include "level/GamePersistent.h"
#include "xrScriptEngine/script_engine.hpp"
#include "base/actor_defs.h"
#include "level/Actor_Flags.h"
#include "item/attachable_item.h"
#include "item/attachment_owner.h"
#include "player/da_aim_assist.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "base/game_event.h"
#include "object/GameObject.h"
#include "item/inventory_item.h"
#include "item/InventoryOwner.h"
#include "object/PHMovementControl.h"
#include "object/PhysicsShellHolder.h"
#include "player/InteractionFocus.h"
#include "player/LandingRoll.h"
#include "player/PdaInHands.h"
#include "player/da_pda3d.h"
#include "player/PlayerCommand.h"
#include "player/MouseTurn.h"
#include "player/PlayerData.h"
#include "player/PlayerMovement.h"
#include "player/QuickSlots.h"
#include "object/Screen.h"
#include "object/seats/SeatDef.h"
#include "object/seats/SeatOccupant.h"
#include "xrInterface/Model/Hud.h"
#include "xrCDB/xr_collide_defs.h"
#include "base/inventory_space.h"
#include "base/xrMessages.h"

namespace
{
// configs\engine\player_view.ltx, player.ltx
struct PlayerKeysData
{
    float drags_after, puts_away_after;

    void Read(const Tuning::Section& in)
    {
        in(drags_after, "drags_after", EPS);
        in(puts_away_after, "puts_away_after");
    }
};
const Tuning::Table<PlayerKeysData> g_player_keys{"engine_player_keys"};

struct PlayerFlightData
{
    float speed, slow, fast;

    void Read(const Tuning::Section& in)
    {
        in(speed, "speed");
        in(slow, "slow");
        in(fast, "fast");
    }
};
const Tuning::Table<PlayerFlightData> g_player_flight{"engine_player_flight"};

// Shows every device of night vision he wears, one in a slot that is attached as well twice.
template <typename Visit>
void EachNightVisionDevice(const CActor& actor, Visit&& visit)
{
    const auto look_at = [&visit](auto* const item)
    {
        CTorch* const torch = smart_cast<CTorch*>(item);
        if (torch && torch->NightVisionEnabled())
            visit(*torch);
    };

    constexpr u16 preferredSlots[]{NVD_SLOT, TORCH_SLOT};
    for (const u16 slot : preferredSlots)
        look_at(actor.inventory().ItemFromSlot(slot));
    for (CAttachableItem* item : actor.attached_objects())
        look_at(item);
}

// The one that is on already, for a vision is ended by the device it was begun with; else the first that can.
CTorch* FindNightVisionDevice(const CActor& actor)
{
    CTorch* device{};
    EachNightVisionDevice(actor, [&device](CTorch& torch)
    {
        if (!device || (torch.GetNightVisionStatus() && !device->GetNightVisionStatus()))
            device = &torch;
    });
    return device;
}
}

bool CActor::Heeds(EGameActions action)
{
    return g_Alive() && !IsTalking() && !GamePersistent().IsTuningHud() &&
        (!m_input_external_handler || m_input_external_handler->authorized(action)) &&
        (!m_movement.Rolls() || FallRollAllowsCommand(action)) && (!IsVaulting() || ActAllowsCommand(action));
}

void CActor::IR_OnKeyboardPress(int cmd) { PressAction(static_cast<EGameActions>(cmd), 1.f); }
void CActor::IR_OnKeyboardHold(int cmd) { HoldAction(static_cast<EGameActions>(cmd), 1.f); }

void CActor::IR_OnControllerPress(int cmd, const ControllerAxisState& state)
{
    const EGameActions action = static_cast<EGameActions>(cmd);
    if (action == kLOOK_AROUND)
        m_gamepad_look.Reset();
    if (!HoldStick(action, state))
        PressAction(action, state.magnitude);
}

void CActor::IR_OnControllerHold(int cmd, const ControllerAxisState& state)
{
    const EGameActions action = static_cast<EGameActions>(cmd);
    if (!HoldStick(action, state))
        HoldAction(action, state.magnitude);
}

void CActor::IR_OnControllerStick(int cmd, const ControllerAxisState& stick, float seconds)
{
    if (cmd != kLOOK_AROUND || !LooksAround())
        return;
    Fvector2 turn = m_gamepad_look.Turn(stick, IsZoomAimingMode(), LookZoom(), seconds);
    turn.mul(m_aim_assist.LookScale());
    TurnView(turn.x, turn.y);
}

bool CActor::LooksAround()
{
    return !IsTalking() && !GamePersistent().IsTuningHud() &&
        (!m_input_external_handler || m_input_external_handler->authorized(kLOOK_AROUND));
}

static bool use_at_once(CActor& actor, const PIItem item)
{
    if (!actor.inventory().MayUse(*item))
        return false;
    actor.inventory().Eat(item, true);

    string1024 text;
    strconcat(sizeof(text), text, StringTable().translate("st_item_used").c_str(), ": ", item->NameItem());
    if (CUIStatic* const notice = screen::notice("item_used", true))
        notice->SetText(text);
    return true;
}

bool CActor::UseQuickSlot(const size_t slot)
{
    if (slot >= QuickSlots::Count() || !screen::has_quick_slots() || !g_quick_use_slots[slot][0])
        return false;
    const PIItem item = inventory().GetQuick(g_quick_use_slots[slot]);
    if (!item)
        return false;
    const bool used = use_at_once(*this, item);
    screen::refresh_quick_slots(*this);
    return used;
}

void CActor::PressAction(EGameActions action, float depth)
{
    if (!Heeds(action) || load_screen_renderer.IsActive())
        return;

    if (action == kWPN_FIRE && inventory().ActiveItem())
    {
        const u16 slot = inventory().GetActiveSlot();
        if (slot == INV_SLOT_3 || slot == INV_SLOT_2)
            m_movement.StopSprint();
    }

    if (m_pda.Press(action))
        return;
    if (const Seat* const seat = sitting().seat(); seat && action != kUSE)
    {
        m_command.Press(action, depth);
        if (seat->def().allow_weapon)
            inventory().Action(static_cast<u16>(action), CMD_START);
        return;
    }
    if (action == kWPN_RELOAD && HandsHoldItem())
    {
        m_reload_held = 0.f;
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
    if (const int slot = QuickUseSlot(action); slot >= 0)
    {
        UseQuickSlot(size_t(slot));
        return;
    }
    switch (action)
    {
    case kSPRINT_TOGGLE:
        // Nobody sprints in a crouch: for a gamepad, which has no button to spare, it is the lower crouch. With the
        // sights up the button holds the breath.
        if (m_movement.CrouchStays() && !IsZoomAimingMode() && pInput->IsCurrentInputTypeController())
            m_movement.ToggleLowCrouch();
        else
            m_movement.ToggleSprint();
        break;
    case kCROUCH_TOGGLE:
    case kCROUCH:
        if (action == kCROUCH_TOGGLE || psActorFlags.test(AF_CROUCH_TOGGLE))
            m_movement.ToggleCrouch();
        else
            m_movement.HoldCrouch();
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
    case kTELL_AROUND: screen::tell_surroundings(); break;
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
        if (auto* const detector = smart_cast<CCustomDetector*>(inventory().ItemFromSlot(DETECTOR_SLOT)))
        {
            detector->ToggleDetector(!!g_player_hud->attached_item(0));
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

    case kUSE_BANDAGE:
    case kUSE_MEDKIT:
        if (const PIItem item = inventory().item(action == kUSE_BANDAGE ? CLSID_IITEM_BANDAGE : CLSID_IITEM_MEDKIT))
            use_at_once(*this, item);
        break;
    default: break;
    }
}

void CActor::IR_OnMouseWheel(float x, float y)
{
    if (fis_zero(y) || GamePersistent().IsTuningHud())
        return;
    if (m_movement.Rolls() || IsVaulting())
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
    const bool was_on_body = cmd == kUSE && LetUseGo();
    if (!g_Alive())
        return;
    if (was_on_body)
        UsePointed();

    if (cmd == kUSE && !psActorFlags.test(AF_MULTI_ITEM_PICKUP))
        m_bPickupMode = false;
    if (cmd == kWPN_RELOAD)
        LetReloadGo();

    if (m_pda.Release(static_cast<EGameActions>(cmd)) || inventory().Action(static_cast<u16>(cmd), CMD_STOP) || sitting())
        return;

    if (cmd == kDROP && b_DropActivated)
        g_PerformDrop();
}

void CActor::HoldAction(EGameActions action, float depth)
{
    if (!Heeds(action))
        return;

    if (sitting())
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
        default: break;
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
    case kUSE: HoldUse(); break;
    case kWPN_RELOAD: HoldReload(); break;
    default: m_command.Hold(action, depth); break;
    }
}

bool CActor::HoldStick(EGameActions action, const ControllerAxisState& stick)
{
    switch (action)
    {
    case kLOOK_AROUND:
        if (LooksAround())
            m_look_push = stick.magnitude;
        return true;
    case kMOVE_AROUND:
        if (!Heeds(action))
            return true;
        m_walk_push = stick.magnitude;
        if (!sitting() && psActorFlags.test(AF_NO_CLIP))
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
    m_pda.Stir();

    if (sitting())
    {
        m_command.Look(right, down);
        return;
    }

    // Mid-roll the view keeps its yaw at a quarter of the sensitivity - steering a tumble is
    // hard - and no pitch at all: the turn belongs to the roll.
    if (m_movement.Rolls())
    {
        right *= m_landing_roll.yaw_sensitivity;
        down = 0.f;
    }
    CCameraBase* camera = cam_Active();
    if (const LookLimit* const limit = LookNow(); limit && cam_active == eacFirstEye)
    {
        right = LookLimit::Turn(OffTheWay(camera->yaw), right, limit->aside);
        down = LookLimit::Turn(camera->pitch, down, limit->up_and_down);
    }
    if (!fis_zero(right))
        camera->Move(right < 0.f ? kLEFT : kRIGHT, _abs(right));
    if (!fis_zero(down))
        camera->Move(down < 0.f ? kDOWN : kUP, _abs(down));
}

float CActor::LookZoom()
{
    // what is in the hands weighs on the view of whoever stands on his feet
    return sitting() ? sitting().seat()->camera().pose.fov / g_fov : cam_Active()->pose.fov / g_fov / GetLookFactor();
}

void CActor::IR_OnMouseMove(float dx, float dy)
{
    if (GamePersistent().IsTuningHud())
        return;

    const Fvector2 turn = g_mouse_view->Turn(dx, dy, LookZoom());
    TurnView(turn.x, turn.y);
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
    const u32 switched = m_movement.Switched();
    return switched | m_command.BodyWish(switched, !psActorFlags.test(AF_CROUCH_TOGGLE));
}

void CActor::ForgetMovement()
{
    m_command = {};
    m_movement.SwitchOff();
}

void CActor::EndMovement()
{
    ForgetMovement();
    AnswerMovement(m_movement.Follow(SenseMovement()));
    g_player_hud->OnMovementChanged(static_cast<EMoveCommand>(0));
}

void CActor::UpdateGamepad(float dt)
{
    GamepadFeel::Update(*this);
    const float look = std::exchange(m_look_push, 0.f), walk = std::exchange(m_walk_push, 0.f);
    if (!g_Alive() || sitting() || !pInput->IsCurrentInputTypeController())
    {
        m_aim_assist.Reset();
        return;
    }
    const Fvector2 turn = m_aim_assist.Update(*this, look, walk, dt);
    if (!fis_zero(turn.x) || !fis_zero(turn.y))
        TurnView(turn.x, turn.y);
}

void CActor::ActorUse()
{
    if (const Seat* const seat = sitting().seat())
    {
        Level().Post({ GEG_PLAYER_DETACH_HOLDER, ID(), GameEvent::Object{ seat->object().ID() } });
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

    if (Level().IR_GetKeyState(CarryKey))
    {
        // Dragging and opening corpse UI in one use action leaves the corpse owned by two systems.
        if (CarryPointed())
            return;
    }

    if (pInput->IsCurrentInputTypeController() && PointsAtBodyToDrag())
    {
        m_use_held = 0.f;
        return;
    }
    UsePointed();
}

void CActor::UsePointed()
{
    if (CGameObject* const object = m_focus.Object(); object && !object->cast_inventory_item())
        object->use(this);

    // Its scripts have had their say: it may be another thing by now, or none.
    CGameObject* const object = m_focus.Object();
    if (!object || !object->nonscript_usable())
        return;
    switch (object->interaction(*this).kind)
    {
    case Interaction::Kind::Box:
        if (CInventoryBox* const box = smart_cast<CInventoryBox*>(object); !box->closed())
            screen::search(*this, *box);
        break;
    case Interaction::Kind::Talk:
        if (!IsTalking())
            RunTalkDialog(object->cast_inventory_owner(), false);
        break;
    case Interaction::Kind::Body:
    {
        CInventoryOwner* const person = object->cast_inventory_owner();
        const CEntityAlive* const body = object->cast_entity_alive();
        if (person && !person->deadbody_closed_status() && body->AlreadyDie() &&
            body->GetLevelDeathTime() + g_player->open_body_after < Device.dwTimeGlobal)
            screen::search(*this, *person);
        break;
    }
    case Interaction::Kind::Seat:
        if (!Level().IR_GetKeyState(CarryKey))
            Level().Post({ GEG_PLAYER_ATTACH_HOLDER, ID(), GameEvent::Object{ object->ID() } });
        break;
    case Interaction::Kind::Item:
    case Interaction::Kind::None: break;
    }
}

bool CActor::PointsAtBodyToDrag()
{
    CGameObject* const object = m_focus.Object();
    const auto* const body = smart_cast<const CPhysicsShellHolder*>(object);
    return body && body->CanBeCarried() && object->interaction(*this).kind == Interaction::Kind::Body;
}

void CActor::HoldUse()
{
    if (m_use_held < 0.f)
        return;
    const float drags_after = g_player_keys->drags_after;
    m_use_held += Device.fTimeDelta;
    const bool points = PointsAtBodyToDrag();
    if (points && m_use_held < drags_after)
    {
        ui::hud().holding = m_use_held / drags_after;
        return;
    }
    LetUseGo();
    if (points)
        CarryPointed();
}

bool CActor::LetUseGo()
{
    if (std::exchange(m_use_held, -1.f) < 0.f)
        return false;
    ui::hud().holding = 0.f;
    return true;
}

// The slot of the animations is not the player's: what lies there is a script's hand at work.
bool CActor::HandsHoldItem() const
{
    if (m_pda.IsShown())
        return true;
    if (inventory().ActiveItem())
        return inventory().GetActiveSlot() != ANIMATION_SLOT;
    const auto* const detector = smart_cast<const CCustomDetector*>(inventory().ItemFromSlot(DETECTOR_SLOT));
    return detector && detector->GetState() != CHUDState::eHidden;
}

void CActor::PutHeldItemAway()
{
    if (m_pda.IsShown())
        da_pda3d::hide_window();
    else if (inventory().ActiveItem())
        inventory().Activate(NO_ACTIVE_SLOT);
    else if (auto* const detector = smart_cast<CCustomDetector*>(inventory().ItemFromSlot(DETECTOR_SLOT)))
        detector->HideDetector(false);
}

void CActor::HoldReload()
{
    if (m_reload_held < 0.f)
        return;
    m_reload_held += Device.fTimeDelta;
    if (m_reload_held < g_player_keys->puts_away_after)
        return;
    m_reload_held = -1.f;
    if (HandsHoldItem())
        PutHeldItemAway();
}

void CActor::LetReloadGo()
{
    if (std::exchange(m_reload_held, -1.f) >= 0.f && Heeds(kWPN_RELOAD) && !sitting())
        inventory().Action(kWPN_RELOAD, CMD_START);
}

bool CActor::CarryPointed()
{
    const collide::rq_result pointed = m_focus.Ray();
    CPhysicsShellHolder* const object = smart_cast<CPhysicsShellHolder*>(pointed.O);
    if (!object || !object->CanBeCarried())
        return false;
    character_physics_support()->movement()->PHCaptureObject(object, static_cast<u16>(pointed.element));
    return true;
}

void CActor::ActorCarry()
{
    CPHMovementControl* movement = character_physics_support()->movement();
    if (movement->PHCapture())
    {
        movement->PHReleaseObject();
        return;
    }

    if (AreHandsBusy())
        return;

    if (CGameObject* const object = m_focus.Object(); object && !object->nonscript_usable())
        return;
    CarryPointed();
}

BOOL CActor::HUDview() const
{
    const Seat* const seat = sitting().seat();
    return IsFocused() && cam_active == eacFirstEye && (!seat || (seat->def().shows_hands() && seat->through_own_eyes()));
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

bool CActor::CoverNightVision(u16 sight)
{
    CTorch* const device = FindNightVisionDevice(*this);
    if (!device)
        return false;
    device->CoverNightVision(sight);
    return true;
}

void CActor::UncoverNightVision(u16 sight)
{
    EachNightVisionDevice(*this, [sight](CTorch& device) { device.UncoverNightVision(sight); });
}

bool CActor::HidesNightVision(u16 sight) const
{
    bool hides = false;
    EachNightVisionDevice(*this, [&hides, sight](const CTorch& device) { hides |= device.HidesNightVision(sight); });
    return hides;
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
    float speed = g_player_flight->speed;
    if (pInput->iGetAsyncKeyState(SDL_SCANCODE_LSHIFT))
        speed *= g_player_flight->slow;
    else if (pInput->iGetAsyncKeyState(SDL_SCANCODE_LALT))
        speed *= g_player_flight->fast;

    Fmatrix heading;
    heading.rotateY(-cam_Active()->GetWorldYaw());
    Fvector step = way;
    heading.transform_dir(step);
    // in a pause as well, where the game's own time stands
    Position().mad(step, speed * Device.fTimeDeltaUnscaled);
    character_physics_support()->movement()->SetPosition(Position());
}
