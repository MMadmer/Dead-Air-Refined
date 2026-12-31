#pragma once

#include "xrInterface/Stage/UIDialogWnd.h"
#include "xrCore/Events/Notifier.h"
#include "xrUICore/Windows/UIWindow.h"

struct CUIDebugState;

class CUIWindow;
class CUIDialogWnd;
class CUICursor;
class CUIBugReportWnd;
class CUIInterfaceColorsWnd;
class CUIModsWnd;
class CUIUpdateWnd;
class CUIMajorUpdateWnd;
class CUIFirstChoicesWnd;
class CUIContentWnd;
class CUISaveIndicator;
class CUIXmsScreenLayers;
struct SoundMusicList;

#include "xrEngine/IInputReceiver.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrInterface/Stage/UIDialogHolder.h"
#include "xrUICore/Callbacks/UIWndCallback.h"
#include "xrUICore/ui_base.h"

class CMainMenu : public IMainMenu,
                  public IInputReceiver,
                  public pureRender,
                  public CDialogHolder,
                  public CUIWndCallback,
                  public CUIResetNotifier
{
    CUIDialogWnd* m_startDialog;

    enum
    {
        flRestoreConsole = (1 << 0),
        flRestorePause = (1 << 1),
        flActive = (1 << 2),
        flNeedChangeCapture = (1 << 3),
        flRestoreCursor = (1 << 4),
        flGameSaveScreenshot = (1 << 5),
        flNeedUIRestart = (1 << 6),
        // the menu opened over a level: the level draws once more, without the menu, for the render
        // target of the game's frame ($user$game_frame)
        flFrameCapture = (1 << 7),
        // since it opened the menu has been in the picture: a loading screen is not over it any more
        flSeen = (1 << 8),
    };
    Flags16 m_Flags;
    string_path m_screenshot_name;
    u32 m_screenshotFrame;
    u32 m_frameCaptureFrame{};

    xr_vector<CUIWindow*> m_pp_draw_wnds;
    UISurface m_layers_surface;

public:
    // the gas mask at the right edge while a save is in flight; it lives as long as the menu
    CUISaveIndicator& SaveIndicator() { return *m_saveIndicator; }

protected:
    CUIBugReportWnd* m_bugReportDialog{};
    CUIInterfaceColorsWnd* m_colorsDialog{};
    CUIModsWnd* m_modsDialog{};
    CUIUpdateWnd* m_updateDialog{};
    CUIMajorUpdateWnd* m_majorUpdateDialog{};
    CUIContentWnd* m_contentDialog{};
    CUIFirstChoicesWnd* m_firstChoices{};
    std::unique_ptr<CUISaveIndicator> m_saveIndicator;
    std::unique_ptr<CUIXmsScreenLayers> m_screenLayers;
    std::unique_ptr<SoundMusicList> m_music; // to begin once the menu is seen
    bool m_quiet{}; // so with the sounds of the world under it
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
    // The frame being drawn is the one a module's screen stands on, or is seen behind the options: the game's interface
    // keeps out of it.
    bool TakesCleanFrame() const;

    bool IgnorePause() override { return true; }

    void IR_OnActivate() override;
    void IR_OnDeactivate() override;

    void IR_OnMousePress(int btn) override;
    void IR_OnMouseRelease(int btn) override;
    void IR_OnMouseHold(int btn) override;
    void IR_OnMouseWheel(float x, float y) override;
    void IR_OnMouseMove(float x, float y) override;

    void IR_OnKeyboardPress(int dik) override;
    void IR_OnKeyboardRelease(int dik) override;
    void IR_OnKeyboardHold(int dik) override;

    void IR_OnTextInput(pcstr text) override;

    void IR_OnControllerPress(int dik, const ControllerAxisState& state) override;
    void IR_OnControllerRelease(int dik, const ControllerAxisState& state) override;
    void IR_OnControllerHold(int dik, const ControllerAxisState& state) override;
    void IR_OnControllerTouch(Fvector2 move) override;

    bool OnRenderPPUI_query();
    void OnRenderPPUI_main();
    void OnRenderPPUI_PP();

    void OnRender() override;
    void OnFrame(void) override;

    void OnTakesOver(bool stop_moves) override;
    void OnDeviceCreate();

    void Screenshot(IRender::ScreenshotMode mode = IRender::SM_NORMAL, LPCSTR name = 0);
    void RegisterPPDraw(CUIWindow* w);
    void UnregisterPPDraw(CUIWindow* w);

    pcstr GetDebugType() override { return "CMainMenu"; }
    bool FillDebugTree(const CUIDebugState& debugState) override;

    void ShowBugReportDialog();
    // Options -> Game -> Interface -> the interface colours
    void ShowInterfaceColorsDialog();
    void ShowModsDialog();
    // Console entry (xms_mods). A latch rather than a call: the command may run from user.ltx
    // before the menu exists, or from the console while the console still owns the input.
    static void RequestModsDialog();
    // Plays as soon as the menu is seen; the list that plays already goes on.
    void AskMusic(const SoundMusicList& music);

    void OnUIReset() override;

    CEventNotifierCallback::CID m_script_reset_event_cid;

private:
    bool EnsureBugReportDialog();
    bool CheckCrashReportDialog();
    bool CheckContentDialog();
    void CheckUpdateDialog();
    bool AskFirstChoices();
    void ChooseScreen();
    void ForgetScreen();
    void DrawScreen();
    void BeHeard();
    void EndQuiet();
    DECLARE_SCRIPT_REGISTER_FUNCTION(CDialogHolder, CUIDialogWnd, CUIWindow);
};

extern CMainMenu* MainMenu();
