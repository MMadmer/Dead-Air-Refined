// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"

#include "xrEngine/XR_IOConsole.h"
#include "xrEngine/xr_ioc_cmd.h"
#include "xrEngine/xr_object.h"
#include "xrScriptEngine/script_engine.hpp"
#include "object/Level.h"
#include "player/Actor.h"
#include "item/InventoryBox.h"
#include "interface/GameUI.h"
#include "xrInterface/Model/InventoryTools.h"
#include "xrInterface/Model/Lessons.h"
#include "xrInterface/Views/Hud/UIHudLook.h"
#include "xrInterface/Views/Hud/UINotice.h"
#include "xrInterface/Views/Inventory/UIActorMenu.h"
#include "xrInterface/Views/Inventory/UIActorMenuHotkeys.h"
#include "xrInterface/Views/Services/UIUpdateWnd.h"
#include "xrInterface/Views/Services/UIFirstChoicesWnd.h"
#include "xrInterface/Views/Services/UIMajorUpdateWnd.h"
#include "xrInterface/Views/Services/UIContentWnd.h"
#include "xrInterface/Views/Talk/UIMessageBoxEx.h"
#include "xrInterface/Views/Menu/UILoadingScreen.h"
#include "xrEngine/xr_level_controller.h"
#include "xrEngine/da_media.h"
#include <SDL3/SDL.h>
#include <ranges>
#include "interface/MainMenu.h"
#include "xrInterface/Stage/Audit.h"
#include "xrInterface/Stage/UIDialogWnd.h"
#include "xrInterface/Stage/PadStage.h"
#include "xrUICore/Paint/UICanvas.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/Cursor/UICursor.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "object/Entity.h"
#include "object/GameObject.h"
#include "item/InventoryOwner.h"
#include "xrInterface/Stage/UIDialogHolder.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"
#include "xrServices/ContentService.h"
#include "xrServices/UpdateService.h"
#include "xrUICore/ui_base.h"
#include "xrUICore/ui_defs.h"
#include "xrUICore/UIMessages.h"
#include "xrUICore/Windows/UIWindow.h"

namespace
{
// the window on top: the main menu's while it is open (over a level too), else the game's
CUIDialogWnd* top_window()
{
    CDialogHolder* holder = MainMenu() && MainMenu()->IsActive() ? static_cast<CDialogHolder*>(MainMenu()) : CurrentGameUI();
    return holder ? holder->TopInputReceiver() : nullptr;
}

enum class Wanted : u8
{
    Trader,
    Body,
    Stash,
    Mutant,
};

bool fits(IGameObject* object, Wanted wanted)
{
    switch (wanted)
    {
    case Wanted::Trader:
    {
        auto* stalker = smart_cast<CAI_Stalker*>(object);
        return stalker && stalker->g_Alive() && stalker->IsTradeEnabled();
    }
    case Wanted::Body:
    {
        auto* stalker = smart_cast<CAI_Stalker*>(object);
        return stalker && !stalker->g_Alive();
    }
    case Wanted::Stash: return smart_cast<CInventoryBox*>(object) != nullptr;
    case Wanted::Mutant:
    {
        auto* monster = smart_cast<CBaseMonster*>(object);
        return monster && !monster->g_Alive();
    }
    }
    return false;
}

// the nearest object of the level that fits, however far away it is
IGameObject* nearest(Wanted wanted)
{
    const Fvector& from = Actor()->Position();
    IGameObject* best{};
    float bestDistance = flt_max;
    for (u32 i = 0, count = Level().Objects.o_count(); i < count; ++i)
    {
        IGameObject* object = Level().Objects.o_get_by_iterator(i);
        if (!object || object->getDestroy() || !fits(object, wanted))
            continue;
        const float distance = from.distance_to_sqr(object->Position());
        if (distance < bestDistance)
        {
            bestDistance = distance;
            best = object;
        }
    }
    return best;
}

// dar_ui_open inventory|trade|upgrade|loot|stash|mutant: one of the actor's windows on the nearest fitting
// object of the level, wherever it stands - the trader does not have to be within reach. A shortcut
// for working on the layouts of these windows.
class CCC_DarUiOpen final : public IConsole_Command
{
public:
    CCC_DarUiOpen(pcstr name) : IConsole_Command(name) { bEmptyArgsHandled = true; }

    void Execute(pcstr args) override
    {
        // user.ltx runs before there is any level or game UI to ask
        if (!g_pGameLevel)
        {
            Msg("! dar_ui_open: no live actor on a level");
            return;
        }
        auto* gameUi = CurrentGameUI();
        CActor* actor = Actor();
        if (!gameUi || !actor || !actor->g_Alive())
        {
            Msg("! dar_ui_open: no live actor on a level");
            return;
        }

        string64 what{};
        scan(args, what);
        if (!what[0] || 0 == xr_stricmp(what, "inventory"))
        {
            if (!gameUi->GetActorMenu().IsShown())
                gameUi->ShowActorMenu();
            return;
        }

        const auto open = [&](Wanted wanted, pcstr kind) -> IGameObject*
        {
            IGameObject* object = nearest(wanted);
            if (!object)
                Msg("! dar_ui_open %s: nothing of the kind on this level", kind);
            else
                Msg("* dar_ui_open %s: [%s] %.1f m away", kind, object->cName().c_str(),
                    actor->Position().distance_to(object->Position()));
            return object;
        };

        if (0 == xr_stricmp(what, "trade"))
        {
            if (IGameObject* object = open(Wanted::Trader, what))
            {
                gameUi->GetActorMenu().SetDistanceExempt(true);
                gameUi->StartTrade(actor, smart_cast<CInventoryOwner*>(object));
            }
        }
        else if (0 == xr_stricmp(what, "talk"))
        {
            // the nearest trader's dialog, as if the use key had been pressed at him: the actor first stands a step
            // in front of him (a partner's scripts end a talk across the map; at 2.5 m they refuse it already)
            if (IGameObject* object = open(Wanted::Trader, what))
            {
                Fvector dir = Fvector().sub(actor->Position(), object->Position());
                dir.y = 0.f;
                if (dir.square_magnitude() < EPS_L)
                    dir.set(0.f, 0.f, 1.f);
                dir.normalize();
                float heading, pitch;
                Fvector().invert(dir).getHP(heading, pitch);
                actor->MoveActor(Fvector().mad(object->Position(), dir, 1.5f), Fvector().set(0.f, -heading, 0.f));
                actor->RunTalkDialog(smart_cast<CInventoryOwner*>(object), false);
            }
        }
        else if (0 == xr_stricmp(what, "upgrade"))
        {
            if (IGameObject* object = open(Wanted::Trader, what))
            {
                gameUi->GetActorMenu().SetDistanceExempt(true);
                gameUi->StartUpgrade(actor, smart_cast<CInventoryOwner*>(object));
            }
        }
        else if (0 == xr_stricmp(what, "loot"))
        {
            if (IGameObject* object = open(Wanted::Body, what))
            {
                gameUi->GetActorMenu().SetDistanceExempt(true);
                gameUi->StartCarBody(actor, smart_cast<CInventoryOwner*>(object));
            }
        }
        else if (0 == xr_stricmp(what, "stash"))
        {
            if (IGameObject* object = open(Wanted::Stash, what))
            {
                gameUi->GetActorMenu().SetDistanceExempt(true);
                gameUi->StartCarBody(actor, smart_cast<CInventoryBox*>(object));
            }
        }
        else if (0 == xr_stricmp(what, "mutant"))
        {
            IGameObject* object = open(Wanted::Mutant, what);
            luabind::functor<void> openLoot;
            if (object && GEnv.ScriptEngine->functor("ui_mutant_loot.open_by_id", openLoot))
                openLoot(object->ID());
        }
        else
            Msg("! dar_ui_open: unknown window [%s]", what);
    }

    void GetStatus(TStatus& status) override { xr_strcpy(status, "inventory|trade|talk|upgrade|loot|stash|mutant"); }
    void Save(IWriter*) override {}

    void fill_tips(vecTips& tips, u32) override
    {
        for (pcstr window : {"inventory", "trade", "talk", "upgrade", "loot", "stash", "mutant"})
            tips.emplace_back(window);
    }
};
// dar_ui_cursor <x> <y>: the cursor to a point of the 1024 x 768 layout space, as if the mouse had
// moved there; what lies under it shows its hint.
class CCC_DarUiCursor final : public IConsole_Command
{
public:
    CCC_DarUiCursor(pcstr name) : IConsole_Command(name) {}

    void Execute(pcstr args) override
    {
        Fvector2 at{};
        if (scan(args, at.x, at.y) != 2)
        {
            Msg("! dar_ui_cursor <x> <y>, in the 1024 x 768 layout space");
            return;
        }
        GetUICursor().SetUICursorPosition(at);
        if (CUIDialogWnd* top = top_window())
            top->OnMouseAction(at.x, at.y, WINDOW_MOUSE_MOVE);
    }

    void Save(IWriter*) override {}
};

// dar_ui_click left|right [<x> <y>]: a click of the top window where the cursor is (or at the point
// given, which the cursor moves to first).
class CCC_DarUiClick final : public IConsole_Command
{
public:
    CCC_DarUiClick(pcstr name) : IConsole_Command(name) {}

    void Execute(pcstr args) override
    {
        string32 button{};
        Fvector2 at = GetUICursor().GetCursorPosition();
        const int read = scan(args, button, at.x, at.y);
        const bool right = 0 == xr_stricmp(button, "right");
        const bool middle = 0 == xr_stricmp(button, "middle");
        if (read < 1 || (!right && !middle && 0 != xr_stricmp(button, "left")))
        {
            Msg("! dar_ui_click left|right|middle [<x> <y>]");
            return;
        }
        CUIDialogWnd* top = top_window();
        if (!top)
            return;
        GetUICursor().SetUICursorPosition(at);
        top->OnMouseAction(at.x, at.y, WINDOW_MOUSE_MOVE);
        // a button takes the release only when it knows the cursor is over it: an update in between
        top->Update();
        top->OnMouseAction(at.x, at.y, right ? WINDOW_RBUTTON_DOWN : (middle ? WINDOW_CBUTTON_DOWN : WINDOW_LBUTTON_DOWN));
        top->OnMouseAction(at.x, at.y, right ? WINDOW_RBUTTON_UP : (middle ? WINDOW_CBUTTON_UP : WINDOW_LBUTTON_UP));
    }

    void Save(IWriter*) override {}
};

// dar_ui_cursor_item <section>: the cursor onto the first cell of the actor menu holding such an item
class CCC_DarUiCursorItem final : public IConsole_Command
{
public:
    CCC_DarUiCursorItem(pcstr name) : IConsole_Command(name) {}

    void Execute(pcstr args) override
    {
        CGameUI* game = CurrentGameUI();
        Fvector2 at;
        if (!game || !game->GetActorMenu().IsShown() || !game->GetActorMenu().FindCellCenter(args, at))
        {
            Msg("! dar_ui_cursor_item: no [%s] on screen", args);
            return;
        }
        GetUICursor().SetUICursorPosition(at);
        game->GetActorMenu().OnMouseAction(at.x, at.y, WINDOW_MOUSE_MOVE);
    }

    void Save(IWriter*) override {}
};

// The loading screen over whatever is on screen, its bar walking from 0 to 100 % every 8 seconds or
// standing at a given per cent, with a tip of the game's: for its layout and its shaders. Esc closes it.
class CUILoadingPreview final : public CUIDialogWnd
{
    UILoadingScreen* m_screen;
    float m_fixed;
    u32 m_start;

public:
    explicit CUILoadingPreview(float fixed) : CUIDialogWnd("CUILoadingPreview"), m_fixed(fixed), m_start(da_media_time())
    {
        SetWndRect(Frect().set(0.f, 0.f, UI_BASE_WIDTH, UI_BASE_HEIGHT));
        m_screen = xr_new<UILoadingScreen>();
        m_screen->SetAutoDelete(true);
        AttachChild(m_screen);
        m_screen->SetLevelName(g_pGameLevel ? Level().name().c_str() : "zaton");
        m_screen->Show(true);
        // the tip whole or none, as IGame_Persistent::LoadTitle shows it
        shared_str header, number, tip;
        if (StringTable().translate("ls_header", header) && StringTable().translate("ls_tip_number", number) &&
            StringTable().translate("ls_tip_7", tip))
        {
            string256 caption;
            xr_sprintf(caption, "%s%d:", number.c_str(), 7);
            m_screen->SetStageTip(header.c_str(), caption, tip.c_str());
        }
        m_screen->SetStageTitle(StringTable().translate("st_loading_details").c_str());
    }

    void Update() override
    {
        CUIDialogWnd::Update();
        const float progress = m_fixed >= 0.f ? m_fixed : float((da_media_time() - m_start) % 8000) / 8000.f;
        m_screen->Update(iFloor(progress * 1000.f), 1000);
    }

    bool OnKeyboardAction(int dik, EUIMessages action) override
    {
        if (action == WINDOW_KEY_PRESSED && IsBinded(kQUIT, dik))
        {
            HideDialog();
            return true;
        }
        return CUIDialogWnd::OnKeyboardAction(dik, action);
    }
};

// dar_ui_dialog update [available|downloading|ready|failed] | update_major | mods | bug_report
// | content [planning|repairing|installing|repaired|failed|space|checking|recovery]
// | crash_prompt | first_choices | loading [<per cent>]: one of the game's dialogs over whatever is on screen, the update
// windows over a made-up release - for their layouts.
class CCC_DarUiDialog final : public IConsole_Command
{
public:
    CCC_DarUiDialog(pcstr name) : IConsole_Command(name) {}

    void Execute(pcstr args) override
    {
        if (!MainMenu())
        {
            Msg("! dar_ui_dialog: the main menu is not up yet");
            return;
        }
        string64 what{}, state{};
        scan(args, what, state);

        const auto texts = std::make_shared<UpdateService::Texts>();
        texts->version = "1.6.1";
        texts->themeEn = texts->themeRu = texts->majorThemeEn = texts->majorThemeRu = "%c[ui_clr_1]Seasons";
        xr_string changes;
        for (int i = 1; i <= 24; ++i)
        {
            string256 line;
            xr_sprintf(line, "- Change %d of the release, a line long enough to wrap in the list of the window.\\n", i);
            changes += line;
        }
        texts->changesEn = texts->changesRu = texts->majorChangesEn = texts->majorChangesRu = changes;
        texts->majorVersion = "2.0.0";
        UpdateService::Snapshot snapshot;
        snapshot.texts = texts;
        snapshot.totalBytes = 734003200;
        snapshot.downloadedBytes = 293601280;

        if (0 == xr_stricmp(what, "update"))
        {
            snapshot.state = UpdateService::State::Available;
            if (0 == xr_stricmp(state, "downloading"))
                snapshot.state = UpdateService::State::Downloading;
            else if (0 == xr_stricmp(state, "ready"))
                snapshot.state = UpdateService::State::Ready;
            else if (0 == xr_stricmp(state, "failed"))
                snapshot.state = UpdateService::State::DownloadFailed;
            static std::unique_ptr<CUIUpdateWnd> window;
            if (!window)
            {
                window = std::make_unique<CUIUpdateWnd>();
                if (!window->Init())
                {
                    window.reset();
                    return;
                }
            }
            if (!window->IsShown())
                window->ShowDialog(true);
            window->Preview(snapshot);
        }
        else if (0 == xr_stricmp(what, "mods"))
        {
            MainMenu()->ShowModsDialog();
        }
        else if (0 == xr_stricmp(what, "update_major"))
        {
            static std::unique_ptr<CUIMajorUpdateWnd> window;
            if (!window)
            {
                window = std::make_unique<CUIMajorUpdateWnd>();
                if (!window->Init())
                {
                    window.reset();
                    return;
                }
            }
            if (!window->IsShown())
                window->ShowDialog(true);
            window->Preview(snapshot);
        }
        else if (0 == xr_stricmp(what, "first_choices"))
        {
            static CUIFirstChoicesWnd window;
            static const bool ready = window.Init();
            if (ready && !window.IsShown())
                window.ShowDialog(true);
        }
        else if (0 == xr_stricmp(what, "bug_report"))
            MainMenu()->ShowBugReportDialog();
        else if (0 == xr_stricmp(what, "content"))
        {
            ContentService::Snapshot content;
            content.state = ContentService::State::Incomplete;
            content.missingBytes = 734003200;
            content.repairTotal = 41943040;
            content.repairDone = 16777216;
            if (0 == xr_stricmp(state, "repairing"))
            {
                content.state = ContentService::State::Repairing;
                content.stage = ContentService::Stage::Downloading;
            }
            else if (0 == xr_stricmp(state, "planning"))
            {
                content.state = ContentService::State::Repairing;
                content.stage = ContentService::Stage::Planning;
            }
            else if (0 == xr_stricmp(state, "installing"))
            {
                content.state = ContentService::State::Repairing;
                content.stage = ContentService::Stage::Installing;
            }
            else if (0 == xr_stricmp(state, "repaired"))
                content.state = ContentService::State::Repaired;
            else if (0 == xr_stricmp(state, "failed"))
                content.failure = ContentService::Failure::Download;
            else if (0 == xr_stricmp(state, "space"))
            {
                content.failure = ContentService::Failure::Space;
                content.spaceRequired = 6442450944;
                content.spaceFree = 2147483648;
            }
            else if (0 == xr_stricmp(state, "checking"))
                content.checking = true;
            else if (0 == xr_stricmp(state, "recovery"))
                content.state = ContentService::State::Recovery;
            static std::unique_ptr<CUIContentWnd> window;
            if (!window)
            {
                window = std::make_unique<CUIContentWnd>();
                if (!window->Init())
                {
                    window.reset();
                    return;
                }
            }
            if (!window->IsShown())
                window->ShowDialog(true);
            window->Preview(content);
        }
        else if (0 == xr_stricmp(what, "crash_prompt"))
        {
            // the bug report's question after a crash, in its own box
            static std::unique_ptr<CUIMessageBoxEx> box;
            if (!box)
                box = std::make_unique<CUIMessageBoxEx>();
            if (box->InitMessageBox("message_box_sys_yes_no") || box->InitMessageBox("message_box_yes_no"))
            {
                box->SetText(StringTable().translate("st_crash_report_detected_prompt").c_str());
                box->ShowDialog(true);
            }
        }
        else if (0 == xr_stricmp(what, "loading"))
        {
            static std::unique_ptr<CUILoadingPreview> window;
            if (window && window->IsShown())
                window->HideDialog();
            window = std::make_unique<CUILoadingPreview>(state[0] ? std::clamp(float(atof(state)) * 0.01f, 0.f, 1.f) : -1.f);
            window->ShowDialog(true);
        }
        else
            Msg("! dar_ui_dialog update [available|downloading|ready|failed] | update_major | mods | bug_report | content [planning|repairing|installing|repaired|failed|space|checking|recovery] | crash_prompt | first_choices | loading [<per cent>]");
    }

    void Save(IWriter*) override {}
};

// dar_ui_media <texture>: which file a texture name stands for (da_media.h) - a video, a GIF, a picture
class CCC_DarUiMedia final : public IConsole_Command
{
public:
    CCC_DarUiMedia(pcstr name) : IConsole_Command(name) {}

    void Execute(pcstr args) override
    {
        static constexpr pcstr kinds[] = { "nothing of these", "Theora video", "AVI", "GIF", "video", "sequence", "picture" };
        string_path fn{};
        const DaMediaKind kind = da_media_resolve(args, fn);
        Msg("* [media] %s: %s %s", args, kinds[size_t(kind)], fn);
    }

    void Save(IWriter*) override {}
};

// dar_ui_hold [alt] [ctrl] [shift] [<key>] | none: the keys the inventory hotkeys read as held
// down until the next call, for a scenario that has no hands.
class CCC_DarUiHold final : public IConsole_Command
{
public:
    CCC_DarUiHold(pcstr name) : IConsole_Command(name) { bEmptyArgsHandled = true; }

    void Execute(pcstr args) override
    {
        u8 modifiers{};
        int key{};
        string64 part;
        for (int i = 0, n = _GetItemCount(args, ' '); i < n; ++i)
        {
            _GetItem(args, i, part, ' ');
            if (0 == xr_stricmp(part, "alt"))
                modifiers |= SInventoryHotkey::Alt;
            else if (0 == xr_stricmp(part, "ctrl"))
                modifiers |= SInventoryHotkey::Ctrl;
            else if (0 == xr_stricmp(part, "shift"))
                modifiers |= SInventoryHotkey::Shift;
            else if (0 != xr_stricmp(part, "none") && part[0])
                key = inventory_hotkeys::key_of(part);
        }
        inventory_hotkeys::set_fake_held(modifiers, key);
    }

    void Save(IWriter*) override {}
};

// dar_ui_key <key>: a key pressed and let go in the top window
class CCC_DarUiKey final : public IConsole_Command
{
public:
    CCC_DarUiKey(pcstr name) : IConsole_Command(name) {}

    void Execute(pcstr args) override
    {
        const int key = inventory_hotkeys::key_of(args);
        CUIDialogWnd* top = top_window();
        if (!key || !top)
        {
            Msg("! dar_ui_key <key>: no such key or no window");
            return;
        }
        top->OnKeyboardAction(key, WINDOW_KEY_PRESSED);
        top->OnKeyboardAction(key, WINDOW_KEY_RELEASED);
    }

    void Save(IWriter*) override {}
};

// dar_pad connect [xbox|playstation|nintendo] | disconnect | <button> 0|1 | <axis> <-1..1>: a gamepad that is not
// there. The names are SDL's: a, b, x, y, back, start, leftshoulder, dpup, leftx, righttrigger...
class CCC_DarPad final : public IConsole_Command
{
    static inline SDL_Joystick* s_pad{};

public:
    CCC_DarPad(pcstr name) : IConsole_Command(name) {}

    void Execute(pcstr args) override
    {
        string64 what = "", value = "";
        scan(args, what, value);

        if (xr_strcmp(what, "connect") == 0 || xr_strcmp(what, "disconnect") == 0)
        {
            if (s_pad)
            {
                const SDL_JoystickID id = SDL_GetJoystickID(s_pad);
                SDL_CloseJoystick(std::exchange(s_pad, nullptr));
                SDL_DetachVirtualJoystick(id);
            }
            if (what[0] == 'd')
                return;

            SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
            SDL_VirtualJoystickDesc desc;
            SDL_INIT_INTERFACE(&desc);
            desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
            desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
            desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
            const bool ps = value[0] == 'p', nx = value[0] == 'n';
            desc.vendor_id = ps ? 0x054c : nx ? 0x057e : 0x045e;
            desc.product_id = ps ? 0x0ce6 : nx ? 0x2009 : 0x0b12;
            desc.name = "Virtual gamepad";
            const SDL_JoystickID id = SDL_AttachVirtualJoystick(&desc);
            s_pad = id ? SDL_OpenJoystick(id) : nullptr;
            Msg("* dar_pad: %s", s_pad ? "connected" : SDL_GetError());
            // A trigger rests at the end of its axis, not in the middle.
            for (const int axis : { SDL_GAMEPAD_AXIS_LEFT_TRIGGER, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER })
                SDL_SetJoystickVirtualAxis(s_pad, axis, SDL_JOYSTICK_AXIS_MIN);
            return;
        }

        const auto button = SDL_GetGamepadButtonFromString(what);
        const auto axis = SDL_GetGamepadAxisFromString(what);
        if (!s_pad || (button == SDL_GAMEPAD_BUTTON_INVALID && axis == SDL_GAMEPAD_AXIS_INVALID))
            Msg("! dar_pad connect [xbox|playstation|nintendo] | disconnect | <button> 0|1 | <axis> <-1..1>");
        else if (button != SDL_GAMEPAD_BUTTON_INVALID)
            SDL_SetJoystickVirtualButton(s_pad, button, atoi(value) != 0);
        else
        {
            const float push = clampr(float(atof(value)), -1.f, 1.f);
            const bool trigger = axis >= SDL_GAMEPAD_AXIS_LEFT_TRIGGER;
            SDL_SetJoystickVirtualAxis(s_pad, axis, Sint16((trigger ? push * 2.f - 1.f : push) * 32767.f));
        }
    }

    void Save(IWriter*) override {}
};
} // namespace

// ui_color_main, ui_color_accent #rrggbb | default: a seed of the game windows' palette (ui_theme.xml) the
// player chose - Options -> Game -> Interface -> the interface colours -, or the theme's own.
class CCC_UIColorSeed final : public IConsole_Command
{
    pcstr m_seed;

public:
    CCC_UIColorSeed(pcstr name, pcstr seed) : IConsole_Command(name), m_seed(seed) {}

    void Execute(pcstr args) override
    {
        string64 value{};
        scan(args, value);
        if (!xr_stricmp(value, "default"))
        {
            UITheme::ResetSeed(m_seed);
            return;
        }
        u32 rgb = 0;
        char* end = nullptr;
        if (value[0] == '#' && xr_strlen(value) == 7)
            rgb = u32(strtoul(value + 1, &end, 16));
        if (!end || *end)
        {
            Msg("! %s #rrggbb | default", cName);
            return;
        }
        UITheme::SetSeed(m_seed, color_rgba((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, 0xFF));
    }

    void GetStatus(TStatus& status) override
    {
        u32 color;
        if (UITheme::SeedChosen(m_seed) && UITheme::Seed(m_seed, color))
            xr_sprintf(status, "#%02X%02X%02X", color_get_R(color), color_get_G(color), color_get_B(color));
        else
            xr_strcpy(status, "default");
    }

    void Info(TInfo& info) override { xr_strcpy(info, "#rrggbb | default"); }
};

// dar_ui_stats: what the interface cost since the last call, for a frame.
class CCC_DarUiStats final : public IConsole_Command
{
    u32 m_frame{};

public:
    CCC_DarUiStats(pcstr name) : IConsole_Command(name) { bEmptyArgsHandled = true; }
    void Execute(pcstr) override
    {
        const UIDrawStats s = GEnv.UIRender->TakeStats();
        const float frames = float(_max(Device.dwFrame - std::exchange(m_frame, Device.dwFrame), 1u));
        Msg("* interface, a frame of %.0f: surfaces drawn %.2f, commands %.1f, taken %.1f, joined %.1f, calls %.1f, bytes %.0f", frames,
            s.opened / frames, s.commands / frames, s.taken / frames, s.joined / frames, s.calls / frames, float(double(s.bytes) / frames));
        string1024 drawn = "";
        for (const UICanvas::Drawn& window : UICanvas::TakeDrawn() | std::views::take(12))
        {
            string128 one;
            xr_sprintf(one, " %s[%s] %u", window.type, window.name.c_str() ? window.name.c_str() : "", window.times);
            xr_strcat(drawn, one);
        }
        if (drawn[0])
            Msg("* drawn anew:%s", drawn);
    }
    void Save(IWriter*) override {}
};

// dar_ui_audit [<part of a name>]: what the screens show wrong, each made anew, and the dialog on top as it stands.
class CCC_DarUiAudit final : public IConsole_Command
{
public:
    CCC_DarUiAudit(pcstr name) : IConsole_Command(name) { bEmptyArgsHandled = true; }
    void Execute(pcstr args) override
    {
        xr_vector<xr_string> faults;
        const size_t made = AuditScreens(args && *args ? args : nullptr, faults);
        if (CDialogHolder* holder = CurrentDialogHolder(); holder && holder->TopInputReceiver())
            AuditWindow(*holder->TopInputReceiver(), "open", faults);
        for (const xr_string& fault : faults)
            Msg("! [ui] %s", fault.c_str());
        Msg("* interface: %zu screens, %zu faults", made, faults.size());
    }
    void Save(IWriter*) override {}
};

// ui_theme <name>: the palette of the interface, one of ui_themes.xml.
class CCC_UITheme final : public IConsole_Command
{
public:
    CCC_UITheme(pcstr name) : IConsole_Command(name) {}

    void Execute(pcstr args) override
    {
        string128 name{};
        scan(args, name);
        UITheme::ChoosePalette(name);
    }
    void GetStatus(TStatus& status) override { xr_strcpy(status, UITheme::Palette().size() ? UITheme::Palette().c_str() : ""); }
    void Info(TInfo& info) override { xr_strcpy(info, "a palette of ui_themes.xml"); }
    void fill_tips(vecTips& tips, u32) override
    {
        for (const UITheme::SPalette& palette : UITheme::Palettes())
            tips.push_back(palette.name);
    }
};

// acc_contrast 0|1: the windows in the colours of <contrast> of ui_themes.xml, whatever palette is chosen.
class CCC_Contrast final : public CCC_Integer
{
public:
    CCC_Contrast(pcstr name) : CCC_Integer(name, reinterpret_cast<int*>(&g_accessibility.contrast), 0, 1) {}

    void Execute(pcstr args) override
    {
        const u32 before = g_accessibility.contrast;
        CCC_Integer::Execute(args);
        if (g_accessibility.contrast != before)
            UITheme::Reset();
    }
};

// ui_lesson_seen <id> <n>: how often the card of a lesson was shown, or that it is learnt. A line for each in the settings.
class CCC_UILessonSeen final : public IConsole_Command
{
public:
    CCC_UILessonSeen(pcstr name) : IConsole_Command(name) {}

    void Execute(pcstr args) override
    {
        string128 id, seen;
        _GetItem(args, 0, id, ' ');
        _GetItem(args, 1, seen, ' ');
        if (_GetItemCount(args, ' ') == 2)
            ui::lessons().Remember(id, xr_strcmp(seen, learnt) ? std::max(atoi(seen), 0) : ui::Lessons::Done);
        else
            InvalidSyntax();
    }
    void Info(TInfo& info) override { xr_strcpy(info, "a lesson of ui_lessons.xml and how often it was shown, or learnt"); }
    void Save(IWriter* settings) override
    {
        for (const ui::Lessons::Memory& lesson : ui::lessons().Shown())
        {
            if (lesson.shown == ui::Lessons::Done)
                settings->w_printf("%s %s %s\r\n", cName, lesson.id.c_str(), learnt);
            else
                settings->w_printf("%s %s %d\r\n", cName, lesson.id.c_str(), lesson.shown);
        }
    }

private:
    static constexpr pcstr learnt = "learnt";
};

// ui_lessons_forget: every lesson is new again.
class CCC_UILessonsForget final : public IConsole_Command
{
public:
    CCC_UILessonsForget(pcstr name) : IConsole_Command(name) { bEmptyArgsHandled = true; }
    void Execute(pcstr) override { ui::lessons().Forget(); }
    void Save(IWriter*) override {}
};

// dar_ui_colors: the window of the interface colours (Options -> Game -> Interface)
class CCC_DarUiColors final : public IConsole_Command
{
public:
    CCC_DarUiColors(pcstr name) : IConsole_Command(name) { bEmptyArgsHandled = true; }
    void Execute(pcstr) override
    {
        if (MainMenu())
            MainMenu()->ShowInterfaceColorsDialog();
    }
    void Save(IWriter*) override {}
};

const xr_token inventory_sort_tokens[] = { { "default", 0 }, { "type", 1 }, { "name", 2 }, { "weight", 3 },
    { "price", 4 }, { "condition", 5 }, { nullptr, 0 } };

// when health and stamina are seen: EHudVitals
const xr_token hud_vitals_tokens[] = { { "st_opt_hud_always", 0 }, { "st_opt_hud_need", 1 }, { "st_opt_hud_key", 2 },
    { "st_opt_hud_never", 3 }, { nullptr, 0 } };

// what the left stick does in windows
const xr_token pad_stick_tokens[] = { { "st_opt_pad_stick_steps", 0 }, { "st_opt_pad_stick_cursor", 1 }, { nullptr, 0 } };

void register_ui_console_commands()
{
    CMD1(CCC_DarUiOpen, "dar_ui_open");
    CMD1(CCC_DarUiCursor, "dar_ui_cursor");
    CMD1(CCC_DarUiClick, "dar_ui_click");
    CMD3(CCC_Token, "ui_inv_sort", &g_inventory_sort, inventory_sort_tokens);
    CMD1(CCC_DarUiHold, "dar_ui_hold");
    CMD1(CCC_DarUiDialog, "dar_ui_dialog");
    CMD1(CCC_DarUiMedia, "dar_ui_media");
    CMD1(CCC_DarUiCursorItem, "dar_ui_cursor_item");
    CMD1(CCC_DarUiKey, "dar_ui_key");
    CMD1(CCC_DarPad, "dar_pad");
    CMD4(CCC_Integer, "ui_inv_hotkeys", (int*)&g_inventory_hotkeys_panel, 0, 1);
    CMD1(CCC_DarUiColors, "dar_ui_colors");
    CMD1(CCC_UITheme, "ui_theme");
    CMD1(CCC_Contrast, "acc_contrast");
    CMD4(CCC_Integer, "ui_lessons", &g_ui_lessons, 0, 1);
    CMD4(CCC_Integer, "ui_first_choices", &g_first_choices, 0, 1000);
    CMD1(CCC_UILessonSeen, "ui_lesson_seen");
    CMD1(CCC_UILessonsForget, "ui_lessons_forget");
    CMD4(CCC_Integer, "ui_captions_large", &g_ui_captions_large, 0, 2);
    CMD4(CCC_Integer, "ui_captions_back", &g_ui_captions_back, 0, 1);
    CMD4(CCC_Integer, "ui_scale", &g_ui_scale, 75, 150);
    CMD3(CCC_Token, "hud_vitals", &g_hud_vitals, hud_vitals_tokens);
    CMD4(CCC_Integer, "hud_belt", &g_hud_belt, 0, 1);
    CMD4(CCC_Integer, "hud_safe_area", &g_hud_safe_area, 0, 10);
    CMD1(CCC_DarUiStats, "dar_ui_stats");
    CMD1(CCC_DarUiAudit, "dar_ui_audit");
    CMD4(CCC_Integer, "dar_ui_compare", &g_ui_compare, 0, 1);
    CMD3(CCC_Token, "pad_ui_stick", (u32*)&g_ui_pad_stick, pad_stick_tokens);
    CMD2(CCC_UIColorSeed, "ui_color_main", "main");
    CMD2(CCC_UIColorSeed, "ui_color_accent", "accent");
}
