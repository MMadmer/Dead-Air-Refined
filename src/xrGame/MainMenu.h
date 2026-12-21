#pragma once

class CUIWindow;
class CUIDialogWnd;
class CUICursor;
class CUIMessageBoxEx;
class CUIBugReportWnd;
class CUIInterfaceColorsWnd;
class CUIModsWnd;
class CUIUpdateWnd;
class CUIMajorUpdateWnd;
class CUIContentWnd;
class CUISaveIndicator;
class CUICommunityPanel;
class CUIXmsScreenLayers;
class CGameSpy_HTTP;
class CGameSpy_Full;

class demo_info_loader;

#include "xrEngine/IInputReceiver.h"
#include "xrEngine/IGame_Persistent.h"
#include "UIDialogHolder.h"
#include "xrUICore/Callbacks/UIWndCallback.h"
#include "xrUICore/ui_base.h"
#include "DemoInfo.h"
#include "ai_space.h"

namespace gamespy_gp
{
class account_manager;
class login_manager;

} // namespace gamespy_gp
namespace gamespy_profile
{
class profile_store;
} // namespace gamespy_profile

struct Patch_Dawnload_Progress
{
    bool IsInProgress{};
    float Progress{};
    shared_str Status{ "" };
    shared_str FileName{ "" };

    [[nodiscard]] bool  GetInProgress() const { return IsInProgress; }
    [[nodiscard]] float GetProgress()   const { return Progress; }
    [[nodiscard]] pcstr GetStatus()     const { return Status.c_str(); }
    [[nodiscard]] pcstr GetFlieName()   const { return FileName.c_str(); }
};

class CMainMenu : public IMainMenu,
                  public IInputReceiver,
                  public pureRender,
                  public CDialogHolder,
                  public CUIWndCallback,
                  public CDeviceResetNotifier,
                  public CUIResetNotifier
{
    CUIDialogWnd* m_startDialog;

    enum
    {
        flRestoreConsole = (1 << 0),
        flRestorePause = (1 << 1),
        flRestorePauseStr = (1 << 2),
        flActive = (1 << 3),
        flNeedChangeCapture = (1 << 4),
        flRestoreCursor = (1 << 5),
        flGameSaveScreenshot = (1 << 6),
        flNeedVidRestart = (1 << 7),
        flNeedUIRestart = (1 << 8),
        // the menu opened over a level: the level draws once more, without the menu, for the render
        // target of the game's frame ($user$game_frame)
        flFrameCapture = (1 << 9),
    };
    Flags16 m_Flags;
    string_path m_screenshot_name;
    u32 m_screenshotFrame;
    u32 m_frameCaptureFrame{};

    xr_vector<CUIWindow*> m_pp_draw_wnds;

    CGameSpy_Full* m_pGameSpyFull{};
    gamespy_gp::account_manager* m_account_mngr{};
    gamespy_gp::login_manager* m_login_mngr{};
    gamespy_profile::profile_store* m_profile_store{};

    demo_info_loader* m_demo_info_loader;

public:
    enum EErrorDlg
    {
        ErrInvalidPassword,
        ErrInvalidHost,
        ErrSessionFull,
        ErrServerReject,
        ErrCDKeyInUse,
        ErrCDKeyDisabled,
        ErrCDKeyInvalid,
        ErrDifferentVersion,
        ErrGSServiceFailed,
        ErrMasterServerConnectFailed,
        NoNewPatch,
        ConnectToMasterServer,
        SessionTerminate,
        LoadingError,
        DownloadMPMap,
        ErrMax,
        ErrNoError = ErrMax,
    };

    Patch_Dawnload_Progress m_sPDProgress;
    Patch_Dawnload_Progress* GetPatchProgress() { return &m_sPDProgress; }
    void CancelDownload();
    gamespy_gp::account_manager* GetAccountMngr();
    gamespy_gp::login_manager* GetLoginMngr();
    gamespy_profile::profile_store* GetProfileStore();

    CGameSpy_Full* GetGS();

    // the gas mask at the right edge while a save is in flight; it lives as long as the menu
    CUISaveIndicator& SaveIndicator() { return *m_saveIndicator; }

protected:
    EErrorDlg m_NeedErrDialog;
    u32 m_start_time;

    shared_str m_downloaded_mp_map_url;
    shared_str m_player_name;
    shared_str m_cdkey;

    xr_vector<CUIMessageBoxEx*> m_pMB_ErrDlgs;
    CUIBugReportWnd* m_bugReportDialog{};
    CUIInterfaceColorsWnd* m_colorsDialog{};
    CUIModsWnd* m_modsDialog{};
    CUIUpdateWnd* m_updateDialog{};
    CUIMajorUpdateWnd* m_majorUpdateDialog{};
    CUIContentWnd* m_contentDialog{};
    std::unique_ptr<CUISaveIndicator> m_saveIndicator;
    std::unique_ptr<CUIXmsScreenLayers> m_screenLayers;
    std::unique_ptr<CUICommunityPanel> m_communityPanel;
    bool m_communityPress{}; // the left button went down on the panel: its release is the panel's too
    bool m_contentDialogFailed{};
    bool m_crashReportChecked{};
    bool ReloadUI();

public:
    u32 m_deactivated_frame;
    void DestroyInternal(bool bForce) override;

    CMainMenu();
    virtual ~CMainMenu();

    void Activate(bool bActive) override;
    bool IsActive() const override;
    bool CanSkipSceneRendering() override;
    bool ShowsWorld() const override;

    bool IgnorePause() override { return true; }

    void IR_OnActivate() override;
    void IR_OnDeactivate() override;

    void IR_OnMousePress(int btn) override;
    void IR_OnMouseRelease(int btn) override;
    void IR_OnMouseHold(int btn) override;
    void IR_OnMouseWheel(float x, float y) override;
    void IR_OnMouseMove(int x, int y) override;

    void IR_OnKeyboardPress(int dik) override;
    void IR_OnKeyboardRelease(int dik) override;
    void IR_OnKeyboardHold(int dik) override;

    void IR_OnTextInput(pcstr text) override;

    void IR_OnControllerPress(int dik, const ControllerAxisState& state) override;
    void IR_OnControllerRelease(int dik, const ControllerAxisState& state) override;
    void IR_OnControllerHold(int dik, const ControllerAxisState& state) override;

    bool OnRenderPPUI_query();
    void OnRenderPPUI_main();
    void OnRenderPPUI_PP();

    void OnRender() override;
    void OnFrame(void) override;

    bool UseIndicators() override { return false; }
    void OnDeviceCreate();

    void Screenshot(IRender::ScreenshotMode mode = IRender::SM_NORMAL, LPCSTR name = 0);
    void RegisterPPDraw(CUIWindow* w);
    void UnregisterPPDraw(CUIWindow* w);

    void SetErrorDialog(EErrorDlg ErrDlg);
    EErrorDlg GetErrorDialogType() const { return m_NeedErrDialog; }
    void CheckForErrorDlg();

    pcstr GetDebugType() override { return "CMainMenu"; }
    bool FillDebugTree(const CUIDebugState& debugState) override;

    void SwitchToMultiplayerMenu();
    void ShowBugReportDialog();
    // Options -> Game -> Interface -> the interface colours
    void ShowInterfaceColorsDialog();
    void ShowModsDialog();
    // Console entry (xms_mods). A latch rather than a call: the command may run from user.ltx
    // before the menu exists, or from the console while the console still owns the input.
    static void RequestModsDialog();

    void OnPatchCheck(bool success);

    void Show_DownloadMPMap(LPCSTR text, LPCSTR url);
    void OnDownloadMPMap_CopyURL(CUIWindow*, void*);
    void OnDownloadMPMap(CUIWindow*, void*);

    void OnSessionTerminate(LPCSTR reason);
    void OnLoadError(LPCSTR module);

    void Show_CTMS_Dialog();
    void Hide_CTMS_Dialog();

    void SetNeedVidRestart();
    void OnDeviceReset() override;
    void OnUIReset() override;

    LPCSTR GetGSVer();

    bool IsCDKeyIsValid();
    bool ValidateCDKey();

    LPCSTR GetPlayerName();
    LPCSTR GetCDKeyFromRegistry();

    demo_info const* GetDemoInfo(LPCSTR file_name);

    CEventNotifierCallback::CID m_script_reset_event_cid;

private:
    bool EnsureGameSpy();
    CUIMessageBoxEx* EnsureErrorDialog(EErrorDlg type);
    bool EnsureBugReportDialog();
    bool CheckCrashReportDialog();
    bool CheckContentDialog();
    void CheckUpdateDialog();
    void DrawProductVersion();
    // the community panel, on the menu's own screen only (not under its dialogs)
    bool CommunityPanelShown();
    void DrawCommunityPanel();
    void ChooseScreen();
    void ForgetScreen();
    void DrawScreen();
    void DrawModOptOutNotice();
    void DrawContentNotice();
    DECLARE_SCRIPT_REGISTER_FUNCTION(CDialogHolder, CUIDialogWnd, CUIWindow);
};

extern CMainMenu* MainMenu();
