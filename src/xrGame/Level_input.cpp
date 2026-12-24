#include "StdAfx.h"
#include "xrEngine/XR_IOConsole.h"
#include "entity_alive.h"
#include "game_sv_base.h"
#include "alife_simulator.h"
#include "alife_simulator_header.h"
#include "xrAICore/Navigation/level_graph.h"
#include "xrEngine/FDemoRecord.h"
#include "ui/UIWeaponWheel.h"
#include "Level.h"
#include "xrEngine/xr_level_controller.h"
#include "game_cl_base.h"
#include "stalker_movement_manager_smart_cover.h"
#include "Inventory.h"
#include "xrServer.h"
#include "xrScriptEngine/script_callback_ex.h"

#include "Actor.h"
#include "HudItem.h"
#include "holder_custom.h"
#include "GameUI.h"
#include "ui/UIDialogWnd.h"
#include "xrEngine/xr_input.h"
#include "xrEngine/xr_object.h"
#include "saved_game_wrapper.h"

#include "Include/xrRender/DebugRender.h"

#ifdef DEBUG
#include "ai/monsters/basemonster/base_monster.h"

// Lain: add
#include "level_debug.h"
#endif

#ifdef DEBUG
extern void try_change_current_entity();
extern void restore_actor();
#endif

// A script scene keeps only movement and the always-available keys (game.only_allow_movekeys).
extern bool g_da_block_all_except_movement;

bool g_bDisableAllInput = false;
bool g_bDisableAllActions = false;
extern float g_fTimeFactor;

namespace
{
constexpr bool is_movement_action(EGameActions action) noexcept
{
    switch (action)
    {
    case kACCEL:
    case kCROUCH:
    case kSPRINT_TOGGLE:
    case kFWD:
    case kBACK:
    case kL_STRAFE:
    case kR_STRAFE:
        return true;
    default:
        return false;
    }
}

bool is_action_disabled(EGameActions action)
{
    return g_bDisableAllActions && !is_movement_action(action);
}

bool is_gamepad_button(int key) { return key > XR_CONTROLLER_BUTTON_INVALID && key < XR_CONTROLLER_BUTTON_MAX; }

// What a key, a button or a trigger is down for. Its hold and its release are of the action it was pressed for,
// whatever the player does since, and who was given the press is given the release.
struct KeyUse
{
    EGameActions action{ kNOTBINDED };
    bool down{};
    bool own{}; // the context's own action, not the one the key has in the whole game
    bool given{}; // to the entity
};
KeyUse s_keys[XR_CONTROLLER_AXIS_MAX];

IInputReceiver* input_entity() { return smart_cast<IInputReceiver*>(smart_cast<CGameObject*>(Level().CurrentEntity())); }

// A press the entity was given ends there, whoever has the input by then: otherwise it would go on firing.
void let_go(int key)
{
    const KeyUse use = std::exchange(s_keys[key], {});
    if (!use.given)
        return;
    if (IInputReceiver* entity = input_entity())
        entity->IR_OnKeyboardRelease(use.action);
}

// While the player aims or drives, a key may have an action of its own.
EKeyContext key_context()
{
    const CActor* actor = smart_cast<CActor*>(Level().CurrentEntity());
    if (!actor || !CurrentGameUI() || CurrentGameUI()->TopInputReceiver())
        return EKeyContext::Undefined;
    if (const CHolderCustom* seat = actor->Holder())
        return seat->KeyContext();
    return actor->IsZoomAimingMode() ? EKeyContext::Aim : EKeyContext::Undefined;
}

void press_key(int key)
{
    let_go(key);
    const EKeyContext context = key_context();
    const EGameActions own = context == EKeyContext::Undefined ? kNOTBINDED : GetBindedAction(key, context);
    const bool is_own = own != kNOTBINDED;
    s_keys[key] = { is_own ? PlainAction(own) : GetBindedAction(key), true, is_own };
}

// A key that went down before anybody listened is resolved as it is first held.
KeyUse& use_of(int key)
{
    if (!s_keys[key].down)
        press_key(key);
    return s_keys[key];
}

// The key the scripts are told of: they know nothing of the contexts and hear the keyboard's key of the action.
int script_key(int key, const KeyUse& use) { return use.own ? GetActionDik(use.action, 0) : key; }

CUIWeaponWheel* open_wheel()
{
    CGameUI* ui = CurrentGameUI();
    CUIWeaponWheel* wheel = ui ? ui->WeaponWheel() : nullptr;
    return wheel && wheel->Opened() ? wheel : nullptr;
}

// The top window takes every press (the debug menu): the scripts' key callbacks ran before the window had the key,
// so a name typed into its search drew, threw, reloaded and walked through the game's and the mods' hotkeys.
bool ui_takes_all_input()
{
    CGameUI* ui = CurrentGameUI();
    CUIDialogWnd* top = ui ? ui->TopInputReceiver() : nullptr;
    return top && top->IsShown() && top->TakesAllInput();
}
}

void CLevel::IR_OnMouseWheel(float x, float y)
{
    if (g_bDisableAllInput || g_bDisableAllActions)
        return;

    if (ui_takes_all_input())
    {
        CurrentGameUI()->IR_UIOnMouseWheel(x, y);
        return;
    }

    /* avo: script callback */
    if (g_actor)
    {
        g_actor->callback(GameObject::eMouseWheel)(y, x);
    }

    if (CurrentGameUI()->IR_UIOnMouseWheel(x, y))
        return;

    if (CUIWeaponWheel* wheel = open_wheel())
    {
        if (!fis_zero(y))
            wheel->Step(y > 0 ? -1 : 1);
        return;
    }

    if (!psActorFlags.test(AF_NO_CLIP))
    {
        if (Device.Paused())
            return;
    }

    if (IInputReceiver* entity = input_entity())
        entity->IR_OnMouseWheel(x, y);
}

void CLevel::IR_OnMousePress(int btn) { IR_OnKeyboardPress(btn); }
void CLevel::IR_OnMouseRelease(int btn) { IR_OnKeyboardRelease(btn); }
void CLevel::IR_OnMouseHold(int btn) { IR_OnKeyboardHold(btn); }

void CLevel::IR_OnMouseMove(float dx, float dy)
{
    if (g_bDisableAllInput)
        return;

    if (ui_takes_all_input())
    {
        CurrentGameUI()->IR_UIOnMouseMove(dx, dy);
        return;
    }

    /* avo: script callback */
    if (g_actor)
    {
        // The scripts hear of whole steps; the rest waits for the next ones.
        m_script_mouse.add({ dx, dy });
        const int x = static_cast<int>(m_script_mouse.x), y = static_cast<int>(m_script_mouse.y);
        m_script_mouse.sub({ float(x), float(y) });
        if (x || y)
            g_actor->callback(GameObject::eMouseMove)(x, y);
    }

    if (CurrentGameUI()->IR_UIOnMouseMove(dx, dy))
        return;

    if (CUIWeaponWheel* wheel = open_wheel())
    {
        wheel->Point(dx, dy);
        return;
    }

    if (!psActorFlags.test(AF_NO_CLIP))
    {
        if (Device.Paused())
            return;
    }

    if (IInputReceiver* entity = input_entity())
        entity->IR_OnMouseMove(dx, dy);
}

// Обработка нажатия клавиш
extern bool g_block_pause;

// Lain: added TEMP!!!
#ifdef DEBUG
extern float g_separate_factor;
extern float g_separate_radius;
#endif

#include "xrScriptEngine/script_engine.hpp"
#include "ai_space.h"

void CLevel::IR_OnKeyboardPress(int key)
{
    if (Device.dwPrecacheFrame)
        return;

    bool b_ui_exist = !!CurrentGameUI();

    press_key(key);
    const KeyUse use = s_keys[key];
    const EGameActions _curr = use.action;
    const int told_key = script_key(key, use);
    if (ui_takes_all_input())
    {
        if (_curr == kSCREENSHOT)
            GEnv.Render->Screenshot();
        else
            CurrentGameUI()->IR_UIOnKeyboardPress(key);
        return;
    }
    const bool actionDisabled = is_action_disabled(_curr);

    // Presses only: the release of a key held before the scene must still reach the game, or it
    // stays pressed forever. Everything below kCAM_1 is movement and look.
    if (g_da_block_all_except_movement)
    {
        const bool allowed = _curr < kCAM_1 || _curr == kPAUSE || _curr == kCONSOLE || _curr == kSCREENSHOT ||
            _curr == kQUIT || _curr == kQUICK_SAVE || _curr == kQUICK_LOAD;
        if (!allowed)
            return;
    }

    /* avo: script callback */
    if (!g_bDisableAllInput && !actionDisabled && g_actor && told_key)
    {
        g_actor->callback(GameObject::eKeyPress)(told_key);
    }

    if (_curr == kPAUSE)
    {
        if (Device.editor_mode())
            return;

        if (!g_block_pause)
        {
            pcstr reason = psActorFlags.test(AF_NO_CLIP) ? "li_pause_key_no_clip" : "li_pause_key";
            Device.Pause(!Device.Paused(), TRUE, TRUE, reason);
        }
        return;
    }

    if (_curr == kEDITOR)
    {
        if (g_dar_debug_menu)
            Device.editor().SwitchToNextState();
        return;
    }

    if (g_bDisableAllInput || actionDisabled)
        return;

    switch (_curr)
    {
    case kSCREENSHOT:
        GEnv.Render->Screenshot();
        return;

    case kCONSOLE:
        if (g_dar_debug_menu)
            Console->Show();
        return;

    case kQUIT:
    {
        if (CUIWeaponWheel* wheel = open_wheel())
        {
            wheel->Cancel();
            return;
        }
        if (b_ui_exist && CurrentGameUI()->TopInputReceiver())
        {
            if (CurrentGameUI()->IR_UIOnKeyboardPress(key))
                return; // special case for mp and main_menu
            CurrentGameUI()->TopInputReceiver()->HideDialog();
        }
        else
        {
            Console->Execute("main_menu");
        }
        return;
    }
    case kALIFE_CMD:
    {
        if (!g_dar_debug_menu)
            return;
        luabind::functor<void> functor;
        if (GEnv.ScriptEngine->functor("sim_combat.start_attack", functor))
            functor();
        else
        {
            Log("! failed to get sim_combat.start_attack functor");
        }
        break;
    }
    } // switch (_curr)

    if (!bReady || !b_ui_exist)
        return;

    // no window is open in a context of the game, and the key's other action is not asked for
    if (!use.own && CurrentGameUI()->IR_UIOnKeyboardPress(key))
        return;

    if (!psActorFlags.test(AF_NO_CLIP))
    {
        if (Device.Paused())
            return;
    }

    if (_curr == kWEAPON_WHEEL)
    {
        CurrentGameUI()->WeaponWheel()->Press();
        return;
    }
    if (CUIWeaponWheel* wheel = open_wheel())
    {
        if (_curr == kWPN_FIRE)
        {
            wheel->Release();
            return;
        }
        if (!is_movement_action(_curr))
        {
            wheel->Cancel();
            return;
        }
    }

    luabind::functor<bool> funct;
    if (GEnv.ScriptEngine->functor("level_input.on_key_press", funct))
    {
        if (funct(told_key, _curr))
            return;
    }

    if (_curr == kQUICK_SAVE)
    {
        Console->Execute("save");
        return;
    }
    if (_curr == kQUICK_LOAD)
    {
#ifdef DEBUG
        FS.get_path("$game_config$")->m_Flags.set(FS_Path::flNeedRescan, TRUE);
        FS.get_path("$game_scripts$")->m_Flags.set(FS_Path::flNeedRescan, TRUE);
        FS.rescan_pathes();
#endif // DEBUG
        string_path saved_game, command;
        strconcat(sizeof(saved_game), saved_game, Core.UserName, " - ", "quicksave");
        if (!CSavedGameWrapper::valid_saved_game(saved_game))
            return;

        strconcat(sizeof(command), command, "load ", saved_game);
        Console->Execute(command);
        return;
    }

    // Raw developer keys (F7 reloads the level, NumPad 5 records a demo) bypass the bindings, so players got
    // them too: only debug builds keep them.
#ifdef DEBUG
    switch (key)
    {
    case SDL_SCANCODE_F7:
    {
        FS.get_path("$game_config$")->m_Flags.set(FS_Path::flNeedRescan, TRUE);
        FS.get_path("$game_scripts$")->m_Flags.set(FS_Path::flNeedRescan, TRUE);
        FS.rescan_pathes();
        NET_Packet net_packet;
        net_packet.w_begin(M_RELOAD_GAME);
        Send(net_packet);
        return;
    }
    case SDL_SCANCODE_KP_5:
    {
;
        if (!pInput->iGetAsyncKeyState(SDL_SCANCODE_LSHIFT))
        {
            Console->Hide();
            Console->Execute("demo_record 1");
        }
    }
    break;

    // Lain: added TEMP!!!
    case SDL_SCANCODE_UP:
    {
        g_separate_factor /= 0.9f;
        break;
    }
    case SDL_SCANCODE_DOWN:
    {
        g_separate_factor *= 0.9f;
        if (g_separate_factor < 0.1f)
        {
            g_separate_factor = 0.1f;
        }
        break;
    }
    case SDL_SCANCODE_LEFT:
    {
        g_separate_radius *= 0.9f;
        if (g_separate_radius < 0)
        {
            g_separate_radius = 0;
        }
        break;
    }
    case SDL_SCANCODE_RIGHT:
    {
        g_separate_radius /= 0.9f;
        break;
    }

    case SDL_SCANCODE_RETURN:
    {
        bDebug = !bDebug;
        return;
    }
    case SDL_SCANCODE_F4:
    {
        if (pInput->iGetAsyncKeyState(SDL_SCANCODE_LALT))
            break;

        if (pInput->iGetAsyncKeyState(SDL_SCANCODE_RALT))
            break;

        bool bOk = false;
        u32 i = 0, j, n = Objects.o_count();
        if (pCurrentEntity)
            for (; i < n; ++i)
                if (Objects.o_get_by_iterator(i) == pCurrentEntity)
                    break;
        if (i < n)
        {
            j = i;
            bOk = false;
            for (++i; i < n; ++i)
            {
                CEntityAlive* tpEntityAlive = smart_cast<CEntityAlive*>(Objects.o_get_by_iterator(i));
                if (tpEntityAlive)
                {
                    bOk = true;
                    break;
                }
            }
            if (!bOk)
                for (i = 0; i < j; ++i)
                {
                    CEntityAlive* tpEntityAlive = smart_cast<CEntityAlive*>(Objects.o_get_by_iterator(i));
                    if (tpEntityAlive)
                    {
                        bOk = true;
                        break;
                    }
                }
            if (bOk)
            {
                IGameObject* tpObject = CurrentEntity();
                IGameObject* __I = Objects.o_get_by_iterator(i);
                IGameObject** I = &__I;

                SetEntity(*I);
                if (tpObject != *I)
                {
                    CActor* pActor = smart_cast<CActor*>(tpObject);
                    if (pActor)
                        pActor->inventory().Items_SetCurrentEntityHud(false);
                }
                if (tpObject)
                {
                    Engine.Sheduler.Unregister(tpObject);
                    Engine.Sheduler.Register(tpObject, TRUE);
                };
                Engine.Sheduler.Unregister(*I);
                Engine.Sheduler.Register(*I, TRUE);

                CActor* pActor = smart_cast<CActor*>(*I);
                if (pActor)
                {
                    pActor->inventory().Items_SetCurrentEntityHud(true);

                    CHudItem* pHudItem = smart_cast<CHudItem*>(pActor->inventory().ActiveItem());
                    if (pHudItem)
                    {
                        pHudItem->OnStateSwitch(pHudItem->GetState(), pHudItem->GetState());
                    }
                }
            }
        }
        return;
    }
    // Lain: added
    case SDL_SCANCODE_F5:
    {
        if (smart_cast<CBaseMonster*>(CurrentEntity()))
        {
            DBG().log_debug_info();
        }
        break;
    }

    case MOUSE_1:
    {
        if (pInput->iGetAsyncKeyState(SDL_SCANCODE_LALT))
        {
            if (smart_cast<CActor*>(CurrentEntity()))
                try_change_current_entity();
            else
                restore_actor();
            return;
        }
        break;
    }
    } // switch (key)
#endif // DEBUG

    if (g_dar_debug_menu && g_consoleBindCmds.execute(key))
        return;

    if (IInputReceiver* entity = input_entity())
    {
        s_keys[key].given = true;
        entity->IR_OnKeyboardPress(_curr);
    }

#ifdef _DEBUG
    IGameObject* obj = Level().Objects.FindObjectByName("monster");
    if (obj)
    {
        CBaseMonster* monster = smart_cast<CBaseMonster*>(obj);
        if (monster)
            monster->debug_on_key(key);
    }
#endif
}

void CLevel::IR_OnKeyboardRelease(int key)
{
    const KeyUse use = use_of(key);
    if (use.action == kWEAPON_WHEEL && CurrentGameUI() && CurrentGameUI()->WeaponWheel())
        CurrentGameUI()->WeaponWheel()->Release();

    if (bReady && !g_bDisableAllInput && !is_action_disabled(use.action))
    {
        /* avo: script callback */
        const int told_key = script_key(key, use);
        if (g_actor && told_key)
            g_actor->callback(GameObject::eKeyRelease)(told_key);

        if (CurrentGameUI() && !use.own)
            CurrentGameUI()->IR_UIOnKeyboardRelease(key);
    }
    let_go(key);
}

void CLevel::IR_OnKeyboardHold(int key)
{
    const KeyUse use = use_of(key);
    if (g_bDisableAllInput || is_action_disabled(use.action))
        return;

    if (ui_takes_all_input())
    {
        CurrentGameUI()->IR_UIOnKeyboardHold(key);
        return;
    }

    /* avo: script callback */
    const int told_key = script_key(key, use);
    if (g_actor && told_key)
    {
        g_actor->callback(GameObject::eKeyHold)(told_key);
    }

#ifdef DEBUG
    // Lain: added
    if (key == SDL_SCANCODE_UP)
    {
        static u32 time = Device.dwTimeGlobal;
        if (Device.dwTimeGlobal - time > 20)
        {
            if (smart_cast<CBaseMonster*>(CurrentEntity()))
            {
                DBG().debug_info_up();
                time = Device.dwTimeGlobal;
            }
        }
    }
    else if (key == SDL_SCANCODE_DOWN)
    {
        static u32 time = Device.dwTimeGlobal;
        if (Device.dwTimeGlobal - time > 20)
        {
            if (smart_cast<CBaseMonster*>(CurrentEntity()))
            {
                DBG().debug_info_down();
                time = Device.dwTimeGlobal;
            }
        }
    }

#endif // DEBUG

    if (CurrentGameUI() && !use.own && CurrentGameUI()->IR_UIOnKeyboardHold(key))
        return;

    if (!psActorFlags.test(AF_NO_CLIP))
    {
        if (Device.Paused())
            return;
    }

    if (IInputReceiver* entity = input_entity())
        entity->IR_OnKeyboardHold(use.action);
}

void CLevel::IR_OnTextInput(pcstr text)
{
    if (!bReady || g_bDisableAllInput)
        return;

    if (CurrentGameUI() && CurrentGameUI()->IR_UIOnTextInput(text))
        return;

    if (IInputReceiver* entity = input_entity())
        entity->IR_OnTextInput(text);
}

void CLevel::IR_OnControllerPress(int key, const ControllerAxisState& state)
{
    if (g_bDisableAllInput)
        return;

    if (is_gamepad_button(key))
    {
        IR_OnKeyboardPress(key);
        return;
    }

    press_key(key);
    const KeyUse use = s_keys[key];
    if (is_action_disabled(use.action))
        return;

    if (ui_takes_all_input())
    {
        CurrentGameUI()->IR_UIOnControllerPress(key, state);
        return;
    }

    /* avo: script callback */
    if (g_actor)
    {
        g_actor->callback(GameObject::eControllerPress)(key, state);
    }

    if (CurrentGameUI() && !use.own && CurrentGameUI()->IR_UIOnControllerPress(key, state))
        return;

    if (CUIWeaponWheel* wheel = open_wheel())
    {
        if (use.action == kLOOK_AROUND)
        {
            wheel->Point(state);
            return;
        }
        if (use.action != kMOVE_AROUND)
        {
            use.action == kWPN_FIRE ? wheel->Release() : wheel->Cancel();
            return;
        }
    }

    if (!psActorFlags.test(AF_NO_CLIP))
    {
        if (Device.Paused())
            return;
    }

    if (IInputReceiver* entity = input_entity())
    {
        s_keys[key].given = true;
        entity->IR_OnControllerPress(use.action, state);
    }
}

void CLevel::IR_OnControllerTouch(Fvector2 move)
{
    if (!g_bDisableAllInput && CurrentGameUI())
        CurrentGameUI()->IR_UIOnControllerTouch(move);
}

// Nobody plays on with a gamepad that has run out of charge.
void CLevel::IR_OnControllerLost()
{
    if (g_actor && g_actor->g_Alive() && !Device.Paused())
        Console->Execute("main_menu");
}

void CLevel::IR_OnControllerRelease(int key, const ControllerAxisState& state)
{
    if (is_gamepad_button(key))
    {
        IR_OnKeyboardRelease(key);
        return;
    }

    const KeyUse use = use_of(key);
    if (!g_bDisableAllInput && !is_action_disabled(use.action))
    {
        /* avo: script callback */
        if (g_actor)
            g_actor->callback(GameObject::eControllerRelease)(key, state);

        if (CurrentGameUI() && !use.own)
            CurrentGameUI()->IR_UIOnControllerRelease(key, state);
    }
    let_go(key);
}

void CLevel::IR_OnControllerHold(int key, const ControllerAxisState& state)
{
    if (g_bDisableAllInput)
        return;

    if (is_gamepad_button(key))
    {
        IR_OnKeyboardHold(key);
        return;
    }

    const KeyUse use = use_of(key);
    if (is_action_disabled(use.action))
        return;

    if (ui_takes_all_input())
    {
        CurrentGameUI()->IR_UIOnControllerHold(key, state);
        return;
    }

    /* avo: script callback */
    if (g_actor)
    {
        g_actor->callback(GameObject::eControllerHold)(key, state);
    }

    if (CurrentGameUI() && !use.own && CurrentGameUI()->IR_UIOnControllerHold(key, state))
        return;

    if (CUIWeaponWheel* wheel = open_wheel())
    {
        if (use.action == kLOOK_AROUND)
            wheel->Point(state);
        if (use.action != kMOVE_AROUND)
            return;
    }

    if (!psActorFlags.test(AF_NO_CLIP))
    {
        if (Device.Paused())
            return;
    }

    if (IInputReceiver* entity = input_entity())
        entity->IR_OnControllerHold(use.action, state);
}

void CLevel::IR_OnControllerAttitudeChange(Fvector change)
{
    if (g_bDisableAllInput)
        return;

    if (g_actor)
    {
        g_actor->callback(GameObject::eControllerAttitudeChange)(change);
    }

    if (!psActorFlags.test(AF_NO_CLIP))
    {
        if (Device.Paused())
            return;
    }

    if (IInputReceiver* entity = input_entity())
        entity->IR_OnControllerAttitudeChange(change);
}

void CLevel::IR_OnActivate()
{
    if (CGameUI* ui = CurrentGameUI())
        ui->MarkForemost(true);

    if (!pInput)
        return;

    for (int i = 0; i < XR_CONTROLLER_AXIS_MAX; i++)
    {
        if (s_keys[i].down && !IR_GetKeyState(i))
            let_go(i);
    }

    for (int i = 0; i < CInput::COUNT_KB_BUTTONS; i++)
    {
        if (IR_GetKeyState(i) && !s_keys[i].given)
        {
            EGameActions action = GetBindedAction(i);
            switch (action)
            {
            case kFWD:
            case kBACK:
            case kL_STRAFE:
            case kR_STRAFE:
            case kLEFT:
            case kRIGHT:
            case kUP:
            case kDOWN:
            case kCROUCH:
            case kACCEL:
            case kL_LOOKOUT:
            case kR_LOOKOUT:
            case kWPN_FIRE:
                IR_OnKeyboardPress(i);
                break;
            };
        };
    }
}

void CLevel::IR_OnDeactivate()
{
    if (CGameUI* ui = CurrentGameUI())
        ui->MarkForemost(false);

    // The player's hands are elsewhere while the world goes on. In a pause a key may as well be down to its end.
    if (Device.Paused())
        return;
    for (int i = 0; i < XR_CONTROLLER_AXIS_MAX; i++)
        let_go(i);
}
