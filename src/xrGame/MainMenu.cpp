#include "StdAfx.h"
#include "MainMenu.h"
#include "xms_menu_world.h"
#include "ui/UIDialogWnd.h"
#include "ui/UIMessageBoxEx.h"
#include "ui/UIBugReportWnd.h"
#include "ui/UIUpdateWnd.h"
#include "ui/UIMajorUpdateWnd.h"
#include "ui/UpdateService.h"
#include "ui/UIContentWnd.h"
#include "ui/ContentService.h"
#include "ui/UIModsWnd.h"
#include "ui/UISaveIndicator.h"
#include "ui/ModUpdateService.h"
#include "ui/ModCatalog.h"
#include "xrEngine/XR_IOConsole.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/x_ray.h"
#include "xrEngine/CameraManager.h"
#include "xrEngine/xr_level_controller.h"
#include "xrUICore/XML/UITextureMaster.h"
#include "ui/UIXmlInit.h"
#include <SDL3/SDL.h>
#include "xrUICore/Buttons/UIBtnHint.h"
#include "xrUICore/Cursor/UICursor.h"
#include "xrGameSpy/GameSpy_Full.h"
#include "xrGameSpy/GameSpy_HTTP.h"
#include "xrGameSpy/GameSpy_Available.h"
#include "xrGameSpy/GameSpy_Browser.h"
#include "xrGameSpy/xrGameSpy.h"
#include "CdkeyDecode/cdkeydecode.h"
#include "xrCore/os_clipboard.h"
#include "xrCore/Debug/CrashReport.h"
#include "xrCore/ProductVersion.h"
#include "xrScriptEngine/script_engine.hpp"
#include "ui/ModOptOut.h"
#include "ui/UIXmsScreenLayers.h"
#include "xms_screens.h"
#include "xms_net.h"
#include "xrCore/XMS/xms_catalog.h"
#include "xrGame/game_type.h"

#include "DemoInfo.h"
#include "DemoInfo_Loader.h"

#include "ui/UICDkey.h"

#ifdef XR_PLATFORM_WINDOWS
#include <shellapi.h>
#pragma comment(lib, "shell32.lib")
#endif

#include "Common/object_broker.h"

#include "account_manager.h"
#include "login_manager.h"
#include "profile_store.h"
#include "xrEngine/xr_input.h"
#include "xrEngine/da_media.h"
#include "ui/RemoteConfig.h"
#include "ui/UICommunityPanel.h"
#include "ui/UIInterfaceColorsWnd.h"
#include "xrUICore/ComboBox/UIComboBox.h"

// fwd. decl.
extern ENGINE_API bool bShowPauseString;

static bool s_modsDialogRequested = false;

//#define DEMO_BUILD

constexpr cpcstr ErrMsgBoxTemplate[] =
{
    "message_box_invalid_pass",
    "message_box_invalid_host",
    "message_box_session_full",
    "message_box_server_reject",
    "message_box_cdkey_in_use",
    "message_box_cdkey_disabled",
    "message_box_cdkey_invalid",
    "message_box_different_version",
    "message_box_gs_service_not_available",
    "message_box_sb_master_server_connect_failed",
    "msg_box_no_new_patch",
    "msg_box_connect_to_master_server",
    "msg_box_kicked_by_server",
    "msg_box_error_loading",
    "message_box_download_level"
};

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
    ZoneScoped;

    // Config-declared opt-outs are read before anything can query them: the update check
    // starts on menu activation and the menu buttons are built on the first page load.
    ModOptOut::LoadFromConfig();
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

    m_downloaded_mp_map_url._set("");

    //-------------------------------------------

    m_NeedErrDialog = ErrNoError;
    m_start_time = 0;

    GetPlayerName();
    GetCDKeyFromRegistry();
    m_demo_info_loader = nullptr;
    m_pMB_ErrDlgs.resize(ErrMax);

    if (!GEnv.isDedicatedServer)
    {
        g_btnHint = xr_new<CUIButtonHint>();
        g_statHint = xr_new<CUIButtonHint>();
    }

    Device.seqFrame.Add(this, REG_PRIORITY_LOW - 1000);
}

CMainMenu::~CMainMenu()
{
    Device.seqFrame.Remove(this);
    XmsMenuWorld::Hide();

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

    xr_delete(m_account_mngr);
    xr_delete(m_login_mngr);
    xr_delete(m_profile_store);
    xr_delete(m_pGameSpyFull);

    xr_delete(m_demo_info_loader);
    delete_data(m_pMB_ErrDlgs);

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

    bool b_is_single = IsGameTypeSingle();

    if (GEnv.isDedicatedServer && bActivate)
        return;

    if (bActivate)
    {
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

        if (b_is_single)
            m_Flags.set(flRestorePause, Device.Paused());

        Console->Hide();

        if (b_is_single)
        {
            m_Flags.set(flRestorePauseStr, bShowPauseString);
            bShowPauseString = FALSE;
            // A world under the menu goes on living: its fire burns, its clock runs.
            if (!m_Flags.test(flRestorePause) && !XmsMenuWorld::Wanted())
                Device.Pause(TRUE, TRUE, FALSE, "mm_activate2");
        }

        g_da_ui_shader.opened = da_media_time();
        if (g_pGameLevel)
        {
            if (b_is_single)
            {
                Device.seqFrame.Remove(g_pGameLevel);
            }
            // The level stays drawn for the next frame, the menu not yet: that frame becomes the render
            // target of the game under the menu, $user$game_frame.
            m_Flags.set(flFrameCapture, TRUE);
            m_frameCaptureFrame = Device.dwFrame;
            GEnv.Render->CaptureMenuFrame();
        };
        Device.seqRender.Add(this, 4); // 1-console 2-cursor 3-tutorial

    }
    else
    {
        m_deactivated_frame = Device.dwFrame;
        m_Flags.set(flActive, FALSE);
        m_Flags.set(flNeedChangeCapture, TRUE);
        // closed before its frame was taken: the level is still drawn and is added again below
        if (m_Flags.test(flFrameCapture) && g_pGameLevel)
            Device.seqRender.Remove(g_pGameLevel);
        m_Flags.set(flFrameCapture, FALSE);

        Device.seqRender.Remove(this);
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
            if (b_is_single)
            {
                Device.seqFrame.Add(g_pGameLevel);
            }
            Device.seqRender.Add(g_pGameLevel);
        };
        if (m_Flags.test(flRestoreConsole))
            Console->Show();

        if (b_is_single)
        {
            if (!m_Flags.test(flRestorePause))
                Device.Pause(FALSE, TRUE, FALSE, "mm_deactivate1");

            bShowPauseString = m_Flags.test(flRestorePauseStr);
        }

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

           I changed Mixed and Debug to do precache only
           instead of resetting entire Device

           XXX: find any problems that may happen
        */
        if (m_Flags.test(flNeedVidRestart))
        {
            m_Flags.set(flNeedVidRestart, FALSE);
#ifdef NDEBUG
            Device.Reset();
#else
            // Do only a precache for Debug and Mixed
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
    IFactoryObject* dlg = NEW_INSTANCE(xray::make_clsid("MAIN_MNU"));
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

void CMainMenu::IR_OnMouseMove(int x, int y)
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
        choice.screen ? choice.screen->id.c_str() : "own", u32(choice.tracks.size()), choice.in_order ? ", in order" : "");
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
    ZoneScoped;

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
/*
void CMainMenu::StartStopMenu(CUIDialogWnd* pDialog, bool bDoHideIndicators)
{
    pDialog->m_bWorkInPause = true;
    CDialogHolder::StartStopMenu(pDialog, bDoHideIndicators);
}*/

// pureFrame
void CMainMenu::OnFrame()
{
    ZoneScoped;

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
            Device.seqFrame.Remove(g_pGameLevel);
            Device.seqRender.Remove(g_pGameLevel);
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
            Device.seqRender.Remove(g_pGameLevel);
            CCameraManager::ResetPP();
        }
    }

    if ((IsActive() || m_sPDProgress.IsInProgress) && m_pGameSpyFull)
    {
        GSUpdateStatus status = m_pGameSpyFull->Update();
        if (status != GSUpdateStatus::ConnectingToMaster)
            Hide_CTMS_Dialog();
        switch (status)
        {
        case GSUpdateStatus::MasterUnreachable:
        case GSUpdateStatus::Unknown: SetErrorDialog(ErrMasterServerConnectFailed); break;
        case GSUpdateStatus::OutOfService: SetErrorDialog(ErrGSServiceFailed); break;
        }
    }

    // the answers to the requests of scripts, in the menu and in the game alike
    XmsNet::Pump();

    if (IsActive())
    {
        // the Mod Browser's thumbnails arrive on a worker; the file system takes them here
        ModCatalog::Tick();
        // Content first: an installation that cannot load a level has nothing useful to say
        // about updates or crash reports until that is fixed.
        if (!CheckContentDialog() && !CheckCrashReportDialog())
        {
            CheckUpdateDialog();
            CheckForErrorDlg();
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
            Device.seqFrame.Add(g_pGameLevel);
            // (the frame for $user$game_frame still has it drawn)
            if (!m_Flags.test(flFrameCapture))
                Device.seqRender.Add(g_pGameLevel);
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

void CMainMenu::SetErrorDialog(EErrorDlg ErrDlg) { m_NeedErrDialog = ErrDlg; };
void CMainMenu::CheckForErrorDlg()
{
    if (m_NeedErrDialog == ErrNoError)
        return;
    if (CUIMessageBoxEx* dialog = EnsureErrorDialog(m_NeedErrDialog))
        dialog->ShowDialog(false);
    m_NeedErrDialog = ErrNoError;
};

bool CMainMenu::FillDebugTree(const CUIDebugState& debugState)
{
#ifndef MASTER_GOLD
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
#else
    UNUSED(debugState);
    return false;
#endif
}

void CMainMenu::SwitchToMultiplayerMenu()
{
    if (EnsureGameSpy())
        m_startDialog->Dispatch(2, 1);
}

bool CMainMenu::EnsureGameSpy()
{
    if (m_pGameSpyFull)
        return true;
    if (GEnv.isDedicatedServer)
        return false;

    m_pGameSpyFull = xr_new<CGameSpy_Full>();
    m_account_mngr = xr_new<gamespy_gp::account_manager>(m_pGameSpyFull->GetGameSpyGP());
    m_login_mngr = xr_new<gamespy_gp::login_manager>(m_pGameSpyFull);
    m_profile_store = xr_new<gamespy_profile::profile_store>();
    return true;
}

CUIMessageBoxEx* CMainMenu::EnsureErrorDialog(EErrorDlg type)
{
    if (type < 0 || type >= ErrMax)
        return nullptr;
    if (m_pMB_ErrDlgs[type])
        return m_pMB_ErrDlgs[type];

    CUIMessageBoxEx* dialog = xr_new<CUIMessageBoxEx>();
    if (!dialog->InitMessageBox(ErrMsgBoxTemplate[type]))
    {
        xr_delete(dialog);
        return nullptr;
    }

    if (type == DownloadMPMap)
    {
        dialog->AddCallbackStr("button_copy", MESSAGE_BOX_COPY_CLICKED,
            CUIWndCallback::void_function(this, &CMainMenu::OnDownloadMPMap_CopyURL));
        dialog->AddCallbackStr(
            "button_yes", MESSAGE_BOX_YES_CLICKED, CUIWndCallback::void_function(this, &CMainMenu::OnDownloadMPMap));
    }

    m_pMB_ErrDlgs[type] = dialog;
    return dialog;
}

gamespy_gp::account_manager* CMainMenu::GetAccountMngr()
{
    return EnsureGameSpy() ? m_account_mngr : nullptr;
}

gamespy_gp::login_manager* CMainMenu::GetLoginMngr()
{
    return EnsureGameSpy() ? m_login_mngr : nullptr;
}

gamespy_profile::profile_store* CMainMenu::GetProfileStore()
{
    return EnsureGameSpy() ? m_profile_store : nullptr;
}

CGameSpy_Full* CMainMenu::GetGS()
{
    return EnsureGameSpy() ? m_pGameSpyFull : nullptr;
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
    else if (automatic && snapshot.state == UpdateService::State::Ready)
        UpdateService::RestartAndApply();

    // A release from a higher major line is announced first and separately - it is not an
    // update this build can install. The ordinary offer, if any, waits its turn: a player can
    // legitimately have both (a fix inside their own major line, and a new major elsewhere).
    if (!snapshot.majorVersion.empty() && !snapshot.majorDismissed && UpdateService::MajorNoticeEnabled())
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
            Msg("* Major release notification shown: %s", snapshot.majorVersion.c_str());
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

void CMainMenu::OnPatchCheck(bool success)
{
    if (!success)
    {
        if (CUIMessageBoxEx* dialog = EnsureErrorDialog(NoNewPatch))
            dialog->ShowDialog(false);
        return;
    }
    if (m_sPDProgress.IsInProgress)
        return;
}

void CMainMenu::OnSessionTerminate(LPCSTR reason)
{
    if (m_NeedErrDialog == SessionTerminate && (Device.dwTimeGlobal - m_start_time) < 8000)
        return;

    m_start_time = Device.dwTimeGlobal;
    LPCSTR str = StringTable().translate("ui_st_kicked_by_server").c_str();
    pstr text;

    if (reason && xr_strlen(reason) && reason[0] == '@')
    {
        STRCONCAT(text, reason + 1);
    }
    else
    {
        STRCONCAT(text, str, " ", reason);
    }

    if (CUIMessageBoxEx* dialog = EnsureErrorDialog(SessionTerminate))
    {
        dialog->SetText(StringTable().translate(text).c_str());
        SetErrorDialog(CMainMenu::SessionTerminate);
    }
}

void CMainMenu::OnLoadError(LPCSTR module)
{
    LPCSTR str = StringTable().translate("ui_st_error_loading").c_str();
    string1024 Text;
    strconcat(sizeof(Text), Text, str, " ");
    xr_strcat(Text, sizeof(Text), module);
    if (CUIMessageBoxEx* dialog = EnsureErrorDialog(LoadingError))
    {
        dialog->SetText(Text);
        SetErrorDialog(CMainMenu::LoadingError);
    }
}

void CMainMenu::CancelDownload()
{
    m_sPDProgress.IsInProgress = false;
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

// -------------------------------------------------------------------------------------------------

LPCSTR AddHyphens(LPCSTR c)
{
    static string64 buf;

    u32 sz = xr_strlen(c);
    u32 j = 0;

    for (u32 i = 1; i <= 3; ++i)
    {
        buf[i * 5 - 1] = '-';
    }

    for (u32 i = 0; i < sz; ++i)
    {
        j = i + iFloor(i / 4.0f);
        buf[j] = c[i];
    }
    buf[sz + iFloor(sz / 4.0f)] = 0;

    return buf;
}

LPCSTR DelHyphens(LPCSTR c)
{
    static string64 buf;

    u32 sz = xr_strlen(c);
    u32 sz1 = _min(iFloor(sz / 4.0f), 3);

    u32 j = 0;
    for (u32 i = 0; i < sz - sz1; ++i)
    {
        j = i + iFloor(i / 4.0f);
        buf[i] = c[j];
    }
    buf[sz - sz1] = 0;

    return buf;
}

// extern	int VerifyClientCheck(const char *key, unsigned short cskey);

bool CMainMenu::IsCDKeyIsValid()
{
#ifdef XR_PLATFORM_WINDOWS
    if (!EnsureGameSpy() || !m_pGameSpyFull->GetGameSpyHTTP())
        return false;
    string64 CDKey = "";
    GetCDKey_FromRegistry(CDKey);

#ifndef DEMO_BUILD
    if (!xr_strlen(CDKey))
        return true;
#endif

    int GameID = 0;
    for (int i = 0; i < 4; i++)
    {
        GetGameID(&GameID, i);
        if (VerifyClientCheck(CDKey, (unsigned short)(GameID)) == 1)
            return true;
    };
    return false;
#else
    return true;
#endif
}

bool CMainMenu::ValidateCDKey()
{
    if (IsCDKeyIsValid())
        return true;
    SetErrorDialog(CMainMenu::ErrCDKeyInvalid);
    return false;
}

void CMainMenu::Show_CTMS_Dialog()
{
    CUIMessageBoxEx* dialog = EnsureErrorDialog(ConnectToMasterServer);
    if (!dialog || dialog->IsShown())
        return;
    dialog->ShowDialog(false);
}

void CMainMenu::Hide_CTMS_Dialog()
{
    CUIMessageBoxEx* dialog = m_pMB_ErrDlgs[ConnectToMasterServer];
    if (!dialog)
        return;
    if (!dialog->IsShown())
        return;
    dialog->HideDialog();
}

LPCSTR CMainMenu::GetGSVer()
{
    static string256 buff;
    xr_strcpy(buff, GetGameVersion());
    return buff;
}

LPCSTR CMainMenu::GetPlayerName()
{
    gamespy_gp::login_manager* l_mngr = m_login_mngr;
    gamespy_gp::profile const* tmp_prof = l_mngr ? l_mngr->get_current_profile() : nullptr;

    if (tmp_prof)
    {
        m_player_name = tmp_prof->unique_nick();
    }
    else
    {
        string512 name;
        GetPlayerName_FromRegistry(name, sizeof(name));
        m_player_name = name;
    }
    return m_player_name.c_str();
}

LPCSTR CMainMenu::GetCDKeyFromRegistry()
{
    string512 key = { 0 };
    GetCDKey_FromRegistry(key);
    m_cdkey._set(key);
    return m_cdkey.c_str();
}

void CMainMenu::Show_DownloadMPMap(LPCSTR text, LPCSTR url)
{
    m_downloaded_mp_map_url._set(url);

    if (CUIMessageBoxEx* downloadMsg = EnsureErrorDialog(DownloadMPMap))
    {
        downloadMsg->SetText(text);
        downloadMsg->SetTextEditURL(url);

        downloadMsg->ShowDialog(false);
    }
    else
    {
        OnDownloadMPMap(nullptr, nullptr);
    }
}

void CMainMenu::OnDownloadMPMap_CopyURL(CUIWindow* w, void* d)
{
    LPCSTR url = m_downloaded_mp_map_url.c_str();
    os_clipboard::copy_to_clipboard(url);
}

void CMainMenu::OnDownloadMPMap(CUIWindow* w, void* d)
{
    LPCSTR url = m_downloaded_mp_map_url.c_str();
#ifdef XR_PLATFORM_WINDOWS
    // The address comes from a server. It is a web address or nothing, and it goes to the shell
    // as an address, never through a command interpreter.
    if (!XMS::Protect::WebAddress(url))
    {
        Msg("! a link that is not a web address is not opened");
        return;
    }
    ShellExecuteA(nullptr, "open", url, nullptr, nullptr, SW_SHOWNORMAL);
#else
    std::string command = "xdg-open " + std::string{url};
    std::ignore = system(command.c_str());
#endif
}

demo_info const* CMainMenu::GetDemoInfo(LPCSTR file_name)
{
    if (!m_demo_info_loader)
    {
        m_demo_info_loader = xr_new<demo_info_loader>();
    }
    return m_demo_info_loader->get_demofile_info(file_name);
}
