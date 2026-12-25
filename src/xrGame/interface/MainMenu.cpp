#include "StdAfx.h"
#include "interface/MainMenu.h"
#include "item/da_gamepad_feedback.h"
#include "interface/xms_menu_world.h"
#include "interface/ui/UIBugReportWnd.h"
#include "interface/ui/UIUpdateWnd.h"
#include "interface/ui/UIMajorUpdateWnd.h"
#include "xrServices/UpdateService.h"
#include "interface/ui/UIContentWnd.h"
#include "xrServices/ContentService.h"
#include "interface/ui/UIModsWnd.h"
#include "interface/ui/UISaveIndicator.h"
#include "xrServices/ModUpdateService.h"
#include "xrServices/ModCatalog.h"
#include "xrEngine/XR_IOConsole.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/Start/StartupProfile.h"
#include "xrEngine/camera/CameraRig.h"
#include "xrEngine/xr_level_controller.h"
#include "xrUICore/XML/UITextureMaster.h"
#include <SDL3/SDL.h>
#include "xrUICore/Buttons/UIBtnHint.h"
#include "xrUICore/Cursor/UICursor.h"
#include "xrCore/Debug/CrashReport.h"
#include "xrCore/ProductVersion.h"
#include "xrScriptEngine/script_engine.hpp"
#include "xrServices/ModOptOut.h"
#include "interface/ui/UIXmsScreenLayers.h"
#include "interface/xms_screens.h"
#include "level/xms_net.h"
#include "xrCore/XMS/xms_catalog.h"

#include "Common/object_broker.h"

#include "xrEngine/xr_input.h"
#include "xrEngine/da_media.h"
#include "xrServices/RemoteConfig.h"
#include "interface/ui/UICommunityPanel.h"
#include "interface/ui/UIInterfaceColorsWnd.h"
#include "xrUICore/ComboBox/UIComboBox.h"
#include "base/ai_space.h"
#include "xrUICore/FontManager/FontManager.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/ui_base.h"
#include "xrUICore/ui_debug.h"
#include "xrUICore/UIMessages.h"

// fwd. decl.
extern bool bShowPauseString;

static bool s_modsDialogRequested = false;


extern bool b_shniaganeed_pp;

CMainMenu* MainMenu() { return (CMainMenu*)g_pGamePersistent->m_pMainMenu; };

static void SetWindowPPMode(CUIWindow* window, bool enabled)
{
    if (enabled)
        MainMenu()->RegisterPPDraw(window);
    else
        MainMenu()->UnregisterPPDraw(window);
}

CMainMenu::CMainMenu()
{
    // Config-declared opt-outs are read before anything can query them: the update check
    // starts on menu activation and the menu buttons are built on the first page load.
    ModOptOut::LoadFromConfig(ModsDisplayText);
    m_saveIndicator = std::make_unique<CUISaveIndicator>();
    // the community panel and the services' addresses come from the mod's repository
    RemoteConfig::Start();
    m_communityPanel = std::make_unique<CUICommunityPanel>();

    CUIWindow::SetPPModeHandler(&SetWindowPPMode);

    class CResetEventCb : public CEventNotifierCallbackWithCid
    {
        CMainMenu* m_mainmenu;

    public:
        CResetEventCb(CID cid, CMainMenu* mm) : CEventNotifierCallbackWithCid(cid), m_mainmenu(mm) {}
        void ProcessEvent() override
        {
            if (m_mainmenu->IsActive())
                m_mainmenu->ReloadUI();
            else
                m_mainmenu->DestroyInternal(true);
        }
    };

    m_script_reset_event_cid = ai().template Subscribe<CResetEventCb>(CAI_Space::EVENT_SCRIPT_ENGINE_RESET, this);

    m_Flags.zero();
    m_startDialog = nullptr;
    m_screenshotFrame = u32(-1);
    if (Device.b_is_Ready)
        OnDeviceCreate();
    g_btnHint = nullptr;
    g_statHint = nullptr;
    m_deactivated_frame = 0;

    g_btnHint = xr_new<CUIButtonHint>();
    g_statHint = xr_new<CUIButtonHint>();
}

CMainMenu::~CMainMenu()
{
    XmsMenuWorld::Hide();
    GEnv.Sound->stop_music(this);

    UpdateService::Shutdown();
    ContentService::Shutdown();
    RemoteConfig::Stop();
    ModUpdateService::Shutdown();
    ModCatalog::Shutdown();

    xr_delete(g_btnHint);
    xr_delete(g_statHint);

    xr_delete(m_startDialog);
    xr_delete(m_bugReportDialog);
    xr_delete(m_colorsDialog);
    xr_delete(m_updateDialog);
    xr_delete(m_majorUpdateDialog);
    xr_delete(m_contentDialog);
    xr_delete(m_modsDialog);

    ai().Unsubscribe(m_script_reset_event_cid, CAI_Space::EVENT_SCRIPT_ENGINE_RESET);
    CUIWindow::SetPPModeHandler(nullptr);
}

void CMainMenu::Activate(bool bActivate)
{
    if (m_Flags.test(flActive) == bActivate)
        return;
    if (m_Flags.test(flGameSaveScreenshot))
        return;
    if ((m_screenshotFrame == Device.dwFrame) || (m_screenshotFrame == Device.dwFrame - 1) ||
        (m_screenshotFrame == Device.dwFrame + 1))
        return;


    if (bActivate)
    {
        GamepadFeel::Rest();
        b_shniaganeed_pp = true;
        Device.Pause(TRUE, FALSE, TRUE, "mm_activate1");
        m_Flags.set(flActive | flNeedChangeCapture, TRUE);

        m_Flags.set(flRestoreCursor, GetUICursor().IsVisible());

        ChooseScreen();
        if (!ReloadUI())
            return;

        UpdateService::StartCheck();
        ContentService::StartVerify();
        // No level means nothing of a module is in use yet. With one loaded the entry is not
        // even in the menu, so there is nobody to show the answer to.
        if (!g_pGameLevel)
            ModUpdateService::StartCheck();

        m_Flags.set(flRestoreConsole, Console->bVisible);

        m_Flags.set(flRestorePause, Device.Paused());

        Console->Hide();

        m_Flags.set(flRestorePauseStr, bShowPauseString);
        bShowPauseString = FALSE;
        // A world under the menu goes on living: its fire burns, its clock runs.
        if (!m_Flags.test(flRestorePause) && !XmsMenuWorld::Wanted())
            Device.Pause(TRUE, TRUE, FALSE, "mm_activate2");

        g_da_ui_shader.opened = da_media_time();
        if (g_pGameLevel)
        {
            g_pGameLevel->SetUpdates(false);
            // The level stays drawn for the next frame, the menu not yet: that frame becomes the render
            // target of the game under the menu, $user$game_frame.
            m_Flags.set(flFrameCapture, TRUE);
            m_frameCaptureFrame = Device.dwFrame;
            GEnv.Render->CaptureMenuFrame();
        };
        Device.overlays.Add(this, CRenderDevice::OverlayMenu);

    }
    else
    {
        m_deactivated_frame = Device.dwFrame;
        m_Flags.set(flActive, FALSE);
        m_Flags.set(flNeedChangeCapture, TRUE);
        // closed before its frame was taken: the level is still drawn and is added again below
        if (m_Flags.test(flFrameCapture) && g_pGameLevel)
            g_pGameLevel->SetDrawn(false);
        m_Flags.set(flFrameCapture, FALSE);

        Device.overlays.Remove(this);
        ForgetScreen();

        const bool show = Console->bVisible;
        if (show)
            Console->Hide();

        IR_Release();
        if (show)
            Console->Show();

        // the menu's windows stay "shown" when it goes: an open list and the colours tried go with it
        CUIComboBox::CloseOpenList();
        if (m_colorsDialog && m_colorsDialog->IsShown())
            m_colorsDialog->HideDialog();
        if (m_startDialog->IsShown())
            m_startDialog->HideDialog();

        CleanInternals();
        if (g_pGameLevel)
        {
            g_pGameLevel->SetUpdates(true);
            g_pGameLevel->SetDrawn(true);
        };
        if (m_Flags.test(flRestoreConsole))
            Console->Show();

        if (!m_Flags.test(flRestorePause))
            Device.Pause(FALSE, TRUE, FALSE, "mm_deactivate1");

        bShowPauseString = m_Flags.test(flRestorePauseStr);

        if (m_Flags.test(flRestoreCursor))
            GetUICursor().Show();

        Device.Pause(FALSE, TRUE, TRUE, "mm_deactivate2");

        /* Xottab_DUTY:

           Original code does Device.Reset() twice
           if we are in main menu and game level exist

           The first time is normal reset
           The second one happens when
           we are closing main menu

           Probable reason is that level needs to be precached

           Debug does the precache only
           instead of resetting entire Device

           XXX: find any problems that may happen
        */
        if (m_Flags.test(flNeedVidRestart))
        {
            m_Flags.set(flNeedVidRestart, FALSE);
#ifdef NDEBUG
            Device.Reset("the menu's options");
#else
            Device.PreCache(20, false);
#endif
        }
    }
}

bool CMainMenu::ReloadUI()
{
    if (m_startDialog)
    {
        if (m_startDialog->IsShown())
            m_startDialog->HideDialog();
        CleanInternals();
    }
    IFactoryObject* dlg = xrGame::CreateObject(xray::make_clsid("MAIN_MNU"));
    if (!dlg)
    {
        m_Flags.set(flActive | flNeedChangeCapture, FALSE);
        return false;
    }
    xr_delete(m_startDialog);

    // The dead menu's script-built windows (the cached options dialog and its floating
    // advanced-video rows) stay alive - and registered in CUIOptionsManager - until Lua
    // collects them. Left to the lazy GC they are iterated by the fresh menu's
    // SetCurrentValues/SaveValues as dangling ghosts: that was the options crash and the
    // "settings revert on their own" class. Two passes: the second frees what the first
    // pass's finalizers released.
    if (GEnv.ScriptEngine && GEnv.ScriptEngine->lua())
    {
        lua_gc(GEnv.ScriptEngine->lua(), LUA_GCCOLLECT, 0);
        lua_gc(GEnv.ScriptEngine->lua(), LUA_GCCOLLECT, 0);
    }

    m_startDialog = smart_cast<CUIDialogWnd*>(dlg);
    // The MAIN_MNU class is backed by a script class, and this runs from the script-engine
    // reset event too - mid-reset the factory can hand back an object that is not a dialog.
    // A menu that failed to rebuild deactivates instead of writing through null.
    if (!m_startDialog)
    {
        Msg("! CMainMenu::ReloadUI: MAIN_MNU did not produce a dialog, the menu stays down");
        xr_delete(dlg);
        m_Flags.set(flActive | flNeedChangeCapture, FALSE);
        return false;
    }
    m_startDialog->m_bWorkInPause = true;
    m_startDialog->ShowDialog(true);
    return true;
}

bool CMainMenu::IsActive() const { return m_Flags.test(flActive); }
bool CMainMenu::CanSkipSceneRendering()
{
    return IsActive() && !m_Flags.test(flGameSaveScreenshot) && !m_Flags.test(flFrameCapture) && !XmsMenuWorld::Shown();
}

bool CMainMenu::ShowsWorld() const { return IsActive() && XmsMenuWorld::Shown(); }

void CMainMenu::IR_OnActivate()
{
    MarkForemost(true);
}

void CMainMenu::IR_OnDeactivate()
{
    MarkForemost(false);
    // a release that will not come here: the panel forgets its press
    m_communityPress = false;
    if (m_communityPanel)
        m_communityPanel->Hide();
}

// IInputReceiver
void CMainMenu::IR_OnMousePress(int btn)
{
    if (!IsActive())
        return;

    // a link of the community panel is the panel's click, not the menu's
    if (btn == MOUSE_1 && CommunityPanelShown() && m_communityPanel->OnMousePress())
    {
        m_communityPress = true;
        return;
    }
    IR_OnKeyboardPress(btn);
};

void CMainMenu::IR_OnMouseRelease(int btn)
{
    if (!IsActive())
        return;

    if (btn == MOUSE_1 && m_communityPress)
    {
        m_communityPress = false;
        m_communityPanel->OnMouseRelease();
        return;
    }
    IR_OnKeyboardRelease(btn);
};

void CMainMenu::IR_OnMouseHold(int btn)
{
    if (!IsActive())
        return;

    IR_OnKeyboardHold(btn);
};

void CMainMenu::IR_OnMouseMove(float x, float y)
{
    if (!IsActive())
        return;
    CDialogHolder::IR_UIOnMouseMove(x, y);
};

bool IWantMyMouseBackScreamed = false;
void CMainMenu::IR_OnKeyboardPress(int dik)
{
    if (!IsActive())
        return;

    if ((pInput->iGetAsyncKeyState(SDL_SCANCODE_LALT) || pInput->iGetAsyncKeyState(SDL_SCANCODE_RALT))
        && (pInput->iGetAsyncKeyState(SDL_SCANCODE_LGUI) || pInput->iGetAsyncKeyState(SDL_SCANCODE_RGUI)))
    {
        IWantMyMouseBackScreamed = true;
        pInput->GrabInput(false);
        Device.SetWindowDraggable(true);
    }

    switch (GetBindedAction(dik))
    {
    case kSCREENSHOT:
        GEnv.Render->Screenshot();
        return;

    case kCONSOLE:
        if (g_dar_debug_menu)
            Console->Show();
        return;

    case kEDITOR:
        if (g_dar_debug_menu)
            Device.editor().SwitchToNextState();
        return;
    default: break;
    }

    CDialogHolder::IR_UIOnKeyboardPress(dik);
};

void CMainMenu::IR_OnKeyboardRelease(int dik)
{
    if (!IsActive())
        return;

    if (IWantMyMouseBackScreamed)
    {
        IWantMyMouseBackScreamed = false;
        pInput->GrabInput(true);
        Device.SetWindowDraggable(false);
    }

    CDialogHolder::IR_UIOnKeyboardRelease(dik);
};

void CMainMenu::IR_OnKeyboardHold(int dik)
{
    if (!IsActive())
        return;

    CDialogHolder::IR_UIOnKeyboardHold(dik);
};

void CMainMenu::IR_OnTextInput(pcstr text)
{
    if (!IsActive())
        return;

    CDialogHolder::IR_UIOnTextInput(text);
}

void CMainMenu::IR_OnMouseWheel(float x, float y)
{
    if (!IsActive())
        return;

    CDialogHolder::IR_UIOnMouseWheel(x, y);
}

void CMainMenu::IR_OnControllerPress(int dik, const ControllerAxisState& state)
{
    if (!IsActive())
        return;

    if (dik > XR_CONTROLLER_BUTTON_INVALID && dik < XR_CONTROLLER_BUTTON_MAX)
    {
        IR_OnKeyboardPress(dik);
        return;
    }
    CDialogHolder::IR_UIOnControllerPress(dik, state);
}

void CMainMenu::IR_OnControllerRelease(int dik, const ControllerAxisState& state)
{
    if (!IsActive())
        return;

    if (dik > XR_CONTROLLER_BUTTON_INVALID && dik < XR_CONTROLLER_BUTTON_MAX)
    {
        IR_OnKeyboardRelease(dik);
        return;
    }
    CDialogHolder::IR_UIOnControllerRelease(dik, state);
}

void CMainMenu::IR_OnControllerHold(int dik, const ControllerAxisState& state)
{
    if (!IsActive())
        return;

    if (dik > XR_CONTROLLER_BUTTON_INVALID && dik < XR_CONTROLLER_BUTTON_MAX)
    {
        IR_OnKeyboardHold(dik);
        return;
    }
    CDialogHolder::IR_UIOnControllerHold(dik, state);
}

void CMainMenu::IR_OnControllerTouch(Fvector2 move)
{
    if (IsActive())
        CDialogHolder::IR_UIOnControllerTouch(move);
}

bool CMainMenu::OnRenderPPUI_query()
{
    return IsActive() && !m_Flags.test(flGameSaveScreenshot) && !m_Flags.test(flFrameCapture) && b_shniaganeed_pp &&
        !XmsMenuWorld::Wanted();
}

// Which screen and music this opening of the menu gets; the windows the menu makes next ask for it.
void CMainMenu::ChooseScreen()
{
    XmsScreens::Choice& choice = XmsScreens::CurrentMenu();
    choice = XmsScreens::Choose(g_pGameLevel ? XMS::ScreenPause : XMS::ScreenMenu, g_pGameLevel ? g_pGameLevel->name().c_str() : nullptr);
    g_ui_backdrop_replaced = choice.module != nullptr;
    Msg("* [screens] %s: %s.%s, %u track(s)%s", g_pGameLevel ? "pause" : "menu", choice.module ? choice.module->id.c_str() : "game",
        choice.screen ? choice.screen->id.c_str() : "own", u32(choice.music.tracks.size()), choice.music.in_order ? ", in order" : "");
    if (!choice.module)
    {
        XmsMenuWorld::Hide();
        return;
    }
    if (!g_pGameLevel && XmsScreens::DrawsWorld(*choice.screen))
        XmsMenuWorld::Show(*choice.module, *choice.screen);
    else
        XmsMenuWorld::Hide();
    if (!m_screenLayers)
        m_screenLayers = std::make_unique<CUIXmsScreenLayers>();
    m_screenLayers->Build(*choice.module, *choice.screen, false);
}

void CMainMenu::ForgetScreen()
{
    // Without a game the world stays loaded while the menu is away (the credits close it and open it again): it is
    // drawn only under the menu, and a game's level takes its place (CGamePersistent::CreateLevel).
    if (g_pGameLevel)
        XmsMenuWorld::Hide();
    g_ui_backdrop_replaced = false;
    if (m_screenLayers)
        m_screenLayers->Clear();
    // So does the music go on under the credits, till a game's level is made.
    if (g_pGameLevel)
        GEnv.Sound->stop_music(this);
}

void CMainMenu::DrawScreen()
{
    if (!m_screenLayers || !m_screenLayers->Built())
        return;
    m_screenLayers->FollowDisplay();
    m_screenLayers->Draw();
}

void CMainMenu::OnRender()
{
    if (m_Flags.test(flGameSaveScreenshot) || m_Flags.test(flFrameCapture))
        return;

    // A world asked for is loaded by the menu's next frame, under the loading screen: until then the frame stays black,
    // never the menu without its world.
    if (XmsMenuWorld::Wanted() && !XmsMenuWorld::Shown())
    {
        GEnv.Render->ClearTarget();
        return;
    }
    // Over a world the menu draws straight onto the frame the world was drawn into.
    if (!XmsMenuWorld::Shown())
        GEnv.Render->RenderMenu();
    StartupProfileMenuRendered();
    if (!OnRenderPPUI_query())
    {
        DrawScreen();
        DoRenderDialogs();
        DrawCommunityPanel();
        DrawProductVersion();
        UI().RenderFont();
        m_saveIndicator->Render();
    }
}

void CMainMenu::OnRenderPPUI_main()
{
    if (!IsActive())
        return;

    if (m_Flags.test(flGameSaveScreenshot) || m_Flags.test(flFrameCapture))
        return;

    UI().pp_start();

    if (OnRenderPPUI_query())
    {
        DrawScreen();
        DoRenderDialogs();
        DrawCommunityPanel();
        DrawProductVersion();
        UI().RenderFont();
        m_saveIndicator->Render();
    }

    UI().pp_stop();
    StartupProfileMenuRendered();
}

void CMainMenu::OnRenderPPUI_PP()
{
    if (!IsActive())
        return;

    if (m_Flags.test(flGameSaveScreenshot) || m_Flags.test(flFrameCapture))
        return;

    UI().pp_start();

    for (auto& window : m_pp_draw_wnds)
        window->Draw();

    UI().pp_stop();
    StartupProfileMenuRendered();
}

void CMainMenu::OnFrame()
{
    if (m_Flags.test(flNeedChangeCapture))
    {
        m_Flags.set(flNeedChangeCapture, FALSE);
        if (m_Flags.test(flActive))
            IR_Capture();
        else
            IR_Release();
    }
    XmsMenuWorld::Pump();
    // A world under the main menu lives. The pause the menu took over a game, or over a screen without a world, is
    // let go once a world is there and no game is: the world would stand still, its camera where the last one was.
    if (IsActive() && !g_pGameLevel && XmsMenuWorld::Shown() && Device.Paused())
        Device.Pause(FALSE, TRUE, FALSE, "menu world");
    // A window over the main menu (the options, a new game, the mods, ...) has the level under it blurred.
    if (IsActive() && XmsMenuWorld::Shown() && TopInputReceiver() && TopInputReceiver() != m_startDialog)
        g_pGamePersistent->AskBackdropBlur(Device.dwFrame);
    CDialogHolder::OnFrame();

    // screenshot stuff
    if (m_Flags.test(flGameSaveScreenshot) && Device.dwFrame > m_screenshotFrame)
    {
        m_Flags.set(flGameSaveScreenshot, FALSE);
        GEnv.Render->Screenshot(IRender::SM_FOR_GAMESAVE, m_screenshot_name);

        if (g_pGameLevel && m_Flags.test(flActive))
        {
            g_pGameLevel->SetUpdates(false);
            g_pGameLevel->SetDrawn(false);
        };

        if (m_Flags.test(flRestoreConsole))
            Console->Show();
    }

    // the game's frame is taken: the level leaves the screen to the menu
    if (m_Flags.test(flFrameCapture) && Device.dwFrame > m_frameCaptureFrame)
    {
        m_Flags.set(flFrameCapture, FALSE);
        // (a save's screenshot asked for meanwhile still needs the level: its own end takes it away)
        if (g_pGameLevel && m_Flags.test(flActive) && !m_Flags.test(flGameSaveScreenshot))
        {
            g_pGameLevel->SetDrawn(false);
            CameraRig::ResetPP();
        }
    }

    // the answers to the requests of scripts, in the menu and in the game alike
    XmsNet::Pump();

    if (IsActive())
    {
        // the Mod Browser's thumbnails arrive on a worker; the file system takes them here
        if (const auto deferred = ModCatalog::Tick())
        {
            XMS::Protect::OriginScope scope(deferred->origin);
            Console->Execute(deferred->command.c_str());
        }
        // Content first: an installation that cannot load a level has nothing useful to say
        // about updates or crash reports until that is fixed.
        if (!CheckContentDialog() && !CheckCrashReportDialog())
        {
            CheckUpdateDialog();
            // a download that finished after the player left the Mods window still owes them
            // the restart question
            const bool modsWanted = s_modsDialogRequested || ModUpdateService::RestartPromptPending();
            if (modsWanted && !g_pGameLevel && TopInputReceiver() == m_startDialog && !Console->bVisible)
            {
                s_modsDialogRequested = false;
                ShowModsDialog();
            }
        }
        if (m_Flags.test(flNeedUIRestart))
        {
            m_Flags.set(flNeedUIRestart, false);
            ReloadUI();
            m_startDialog->SendMessage(m_startDialog, MAIN_MENU_RELOADED, nullptr);
        }
    }
}

void CMainMenu::OnDeviceCreate() {}
void CMainMenu::Screenshot(IRender::ScreenshotMode mode, LPCSTR name)
{
    if (mode != IRender::SM_FOR_GAMESAVE)
    {
        GEnv.Render->Screenshot(mode, name);
    }
    else
    {
        m_Flags.set(flGameSaveScreenshot, TRUE);
        xr_strcpy(m_screenshot_name, name);
        if (g_pGameLevel && m_Flags.test(flActive))
        {
            g_pGameLevel->SetUpdates(true);
            // (the frame for $user$game_frame still has it drawn)
            if (!m_Flags.test(flFrameCapture))
                g_pGameLevel->SetDrawn(true);
        };
        m_screenshotFrame = Device.dwFrame + 1;
        m_Flags.set(flRestoreConsole, Console->bVisible);
        Console->Hide();
    }
}

void CMainMenu::RegisterPPDraw(CUIWindow* w)
{
    UnregisterPPDraw(w);
    m_pp_draw_wnds.push_back(w);
}

void CMainMenu::UnregisterPPDraw(CUIWindow* w)
{
    m_pp_draw_wnds.erase(std::remove(m_pp_draw_wnds.begin(), m_pp_draw_wnds.end(), w), m_pp_draw_wnds.end());
}

bool CMainMenu::FillDebugTree(const CUIDebugState& debugState)
{
    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnDoubleClick | ImGuiTreeNodeFlags_OpenOnArrow;
    if (debugState.selected == this)
        flags |= ImGuiTreeNodeFlags_Selected;

    const bool open = ImGui::TreeNodeEx(this, flags, "Main menu (%s)", GetDebugType());
    if (ImGui::IsItemClicked())
        debugState.select(this);

    if (open)
    {
        CDialogHolder::FillDebugTree(debugState);
        if (m_startDialog)
            m_startDialog->FillDebugTree(debugState);
        else
            ImGui::BulletText("Please, open main menu to see it's structure");
        ImGui::TreePop();
    }

    return open;
}

bool CMainMenu::EnsureBugReportDialog()
{
    if (!m_bugReportDialog)
    {
        m_bugReportDialog = xr_new<CUIBugReportWnd>();
        if (!m_bugReportDialog->Init())
        {
            xr_delete(m_bugReportDialog);
            Msg("! Failed to initialize the bug report window");
            return false;
        }
    }
    return true;
}

void CMainMenu::ShowBugReportDialog()
{
    if (EnsureBugReportDialog())
        m_bugReportDialog->ShowManual();
}

void CMainMenu::ShowInterfaceColorsDialog()
{
    if (!m_colorsDialog)
    {
        m_colorsDialog = xr_new<CUIInterfaceColorsWnd>();
        if (!m_colorsDialog->Init())
        {
            xr_delete(m_colorsDialog);
            Msg("! Failed to initialize the interface colours window");
            return;
        }
    }
    if (!m_colorsDialog->IsShown())
        m_colorsDialog->ShowDialog(true);
}

void CMainMenu::RequestModsDialog() { s_modsDialogRequested = true; }

void CMainMenu::ShowModsDialog()
{
    if (!m_modsDialog)
    {
        m_modsDialog = xr_new<CUIModsWnd>();
        if (!m_modsDialog->Init())
        {
            xr_delete(m_modsDialog);
            Msg("! Failed to initialize the mods window");
            return;
        }
    }
    if (!m_modsDialog->IsShown())
        m_modsDialog->ShowDialog(true);
}

bool CMainMenu::CheckCrashReportDialog()
{
    if (m_crashReportChecked)
        return m_bugReportDialog && m_bugReportDialog->IsCrashReportPromptShown();

    m_crashReportChecked = true;
    const pcstr reportPath = CrashReporter::PendingCrashReportPath();
    if (!reportPath || !*reportPath || !EnsureBugReportDialog())
        return false;

    Msg("* Crash report notification shown");
    m_bugReportDialog->ShowCrashReport(reportPath);
    return true;
}

bool CMainMenu::CheckContentDialog()
{
    if (!ContentService::PlayBlocked())
    {
        // The block can clear under the dialog - the verification pass finishes and finds the
        // installation intact. This window has no Escape and one button, which quits the game,
        // so leaving it up would trap a player whose problem has just gone away.
        if (m_contentDialog && m_contentDialog->IsShown())
        {
            Msg("* Content notification dismissed - the installation verified clean");
            m_contentDialog->HideDialog();
        }
        return false;
    }

    if (TopInputReceiver() != m_startDialog)
        return m_contentDialog && m_contentDialog->IsShown();

    if (!m_contentDialog)
    {
        // One attempt. Without the latch a failed Init() is retried, and logged, on every
        // frame for the rest of the session.
        if (m_contentDialogFailed)
            return false;

        m_contentDialog = xr_new<CUIContentWnd>();
        if (!m_contentDialog->Init())
        {
            xr_delete(m_contentDialog);
            m_contentDialogFailed = true;
            // The banner and the play gate still hold, so a failed dialog degrades the
            // message, not the protection.
            Msg("! Failed to initialize the content window");
            return false;
        }
    }

    if (!m_contentDialog->IsShown())
    {
        Msg("* Content notification shown: %s", ContentService::BlockReason().c_str());
        m_contentDialog->ShowDialog(true);
    }
    return true;
}

void CMainMenu::CheckUpdateDialog()
{
    const UpdateService::Snapshot snapshot = UpdateService::GetSnapshot();

    // QA (-qa_update_auto, beside -qa_update): the offer is taken and installed with nobody at the
    // keyboard, through the same calls the window's buttons make.
    static const bool automatic = Core.Params && strstr(Core.Params, "-qa_update_auto");
    if (automatic && snapshot.state == UpdateService::State::Available)
        UpdateService::StartDownload();
    else if (automatic && snapshot.state == UpdateService::State::Ready && UpdateService::RestartAndApply())
        Console->Execute("quit");

    // A release from a higher major line is announced first and separately - it is not an
    // update this build can install. The ordinary offer, if any, waits its turn: a player can
    // legitimately have both (a fix inside their own major line, and a new major elsewhere).
    if (!snapshot.texts->majorVersion.empty() && !snapshot.majorDismissed && UpdateService::MajorNoticeEnabled())
    {
        if (TopInputReceiver() != m_startDialog)
            return;
        if (!m_majorUpdateDialog)
        {
            m_majorUpdateDialog = xr_new<CUIMajorUpdateWnd>();
            if (!m_majorUpdateDialog->Init())
            {
                xr_delete(m_majorUpdateDialog);
                Msg("! Failed to initialize the major release window");
                UpdateService::DismissMajor();
                return;
            }
        }
        if (!m_majorUpdateDialog->IsShown())
        {
            Msg("* Major release notification shown: %s", snapshot.texts->majorVersion.c_str());
            m_majorUpdateDialog->ShowDialog(true);
        }
        return;
    }

    if (snapshot.state != UpdateService::State::Available || TopInputReceiver() != m_startDialog)
        return;

    if (!m_updateDialog)
    {
        m_updateDialog = xr_new<CUIUpdateWnd>();
        if (!m_updateDialog->Init())
        {
            xr_delete(m_updateDialog);
            Msg("! Failed to initialize the update window");
            UpdateService::Dismiss();
            return;
        }
    }

    if (!m_updateDialog->IsShown())
    {
        Msg("* Update notification shown");
        m_updateDialog->ShowDialog(true);
    }
}

bool CMainMenu::CommunityPanelShown()
{
    return m_communityPanel && g_dar_community_links && m_startDialog && TopInputReceiver() == m_startDialog;
}

void CMainMenu::DrawCommunityPanel()
{
    if (CommunityPanelShown())
        m_communityPanel->Draw();
    else if (m_communityPanel)
        m_communityPanel->Hide();
}

void CMainMenu::DrawProductVersion()
{
    CGameFont* font = UI().Font().pFontGraffiti19Russian;
    if (!font)
        return;

    font->SetAligment(CGameFont::alRight);
    font->SetColor(color_rgba(135, 123, 116, 255));
    font->OutI(0.97f, 0.927f, "%s v%s", DeadAirRefined::ProductName, DeadAirRefined::Version);

    DrawModOptOutNotice();
    DrawContentNotice();
}

void CMainMenu::DrawModOptOutNotice()
{
    if (!ModOptOut::AutoUpdateDisabled())
        return;

    CGameFont* font = UI().Font().pFontGraffiti19Russian;
    if (!font)
        return;

    // Built once: the list only changes when a mod declares itself, which happens before
    // the menu is on screen.
    static shared_str cached_names;
    static size_t cached_count = 0;
    const auto& mods = ModOptOut::DisablingMods();
    if (cached_count != mods.size())
    {
        cached_count = mods.size();
        string4096 names{};
        for (size_t i = 0; i < mods.size(); ++i)
        {
            if (i)
                xr_strcat(names, ", ");
            xr_strcat(names, mods[i].c_str());
        }
        cached_names = names;
    }

    // Bottom centre, below the version line, in red - the player must see that this
    // installation no longer updates itself and why.
    font->SetAligment(CGameFont::alCenter);
    font->SetColor(color_rgba(220, 60, 50, 255));
    font->OutI(0.0f, 0.965f, "%s %s", CStringTable().translate("ui_mm_auto_update_disabled").c_str(),
        cached_names.c_str());
    font->SetAligment(CGameFont::alRight);
}

void CMainMenu::DrawContentNotice()
{
    // The window says it all while it is up; the banner is for the menu behind other windows.
    if (!ContentService::PlayBlocked() || (m_contentDialog && m_contentDialog->IsShown()))
        return;

    CGameFont* font = UI().Font().pFontGraffiti19Russian;
    if (!font)
        return;

    // Above the version line, not below it. OutI maps y from [-1,1] onto the full height, so
    // the three bottom lines sit 0.927 / 0.965 for version and mod opt-out; a fourth wedged
    // between them would overlap the version glyph by most of its height. This one goes above.
    font->SetAligment(CGameFont::alCenter);
    font->SetColor(color_rgba(220, 60, 50, 255));
    const ContentService::Snapshot snapshot = ContentService::GetSnapshot();
    pcstr text = "ui_mm_content_incomplete";
    if (snapshot.state == ContentService::State::Recovery || !snapshot.repairable)
        text = "ui_mm_content_reinstall";
    else if (snapshot.state == ContentService::State::Repairing)
        text = "ui_mm_content_downloading";
    else if (snapshot.state == ContentService::State::Repaired)
        text = "ui_mm_content_restart";
    font->OutI(0.0f, 0.870f, "%s", CStringTable().translate(text).c_str());
    font->SetAligment(CGameFont::alRight);
}

void CMainMenu::DestroyInternal(bool bForce)
{
    if (m_startDialog && ((m_deactivated_frame < Device.dwFrame + 4) || bForce))
    {
        m_startDialog->HideDialog();
        xr_delete(m_startDialog);

        // Same sweep as ReloadUI: retire the menu's script-built windows from the
        // options registry now instead of whenever the GC gets to them.
        if (GEnv.ScriptEngine && GEnv.ScriptEngine->lua())
        {
            lua_gc(GEnv.ScriptEngine->lua(), LUA_GCCOLLECT, 0);
            lua_gc(GEnv.ScriptEngine->lua(), LUA_GCCOLLECT, 0);
        }
    }
}

void CMainMenu::SetNeedVidRestart() { m_Flags.set(flNeedVidRestart, TRUE); }
void CMainMenu::OnDeviceReset()
{
    if (IsActive() && g_pGameLevel)
        SetNeedVidRestart();
}

void CMainMenu::OnUIReset()
{
    // At this point, we may still be executing Lua script.
    // It is not safe to recreate the menu here.
    m_Flags.set(flNeedUIRestart, true);
}
