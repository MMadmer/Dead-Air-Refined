#pragma once
#include "xrInterface/Model/ViewModel.h"
#include "xrInterface/Stage/UIDialogWnd.h"
#include "xrUICore/UIMessages.h"

class CUI3tButton;
class CUIShape;
class CUIStatic;
class CUITabControl;
class CUIXml;
class UIHint;

class CUIActorInfoWnd;
class CUIFactionWarWnd;
class CUILogsWnd;
class CUIMapWnd;
class CUIPdaLayout;
class CUIPdaNoise;
class CUIRankingWnd;
class CUITaskWnd;

// The PDA: its glass, its tabs, the clock and the page that is open. The page tells the window what the buttons of the
// gamepad do on it (CUIPdaPage).
class CUIPdaWnd final : public CUIDialogWnd
{
    using inherited = CUIDialogWnd;

public:
    // The pages; null where the layouts have none.
    CUIMapWnd* pUIMapWnd{};
    CUITaskWnd* pUITaskWnd{};
    CUIFactionWarWnd* pUIFactionWarWnd{};
    CUIActorInfoWnd* pUIActorInfo{};
    CUIRankingWnd* pUIRankingWnd{};
    CUILogsWnd* pUILogsWnd{};

    CUIPdaWnd();
    ~CUIPdaWnd() override;

    void Reset() override;
    void Draw() override;
    void Update() override;
    void Show(bool status) override;
    void SendMessage(CUIWindow* pWnd, s16 msg, void* pData = nullptr) override;

    // The PDA on the device in the player's hands opens and closes by these as well: the scripts' key comes here.
    void ShowDialog(bool bDoHideIndicators) override;
    void HideDialog() override;
    // The base goes straight to the dialog holder, which the window on the device does not have.
    void ShowOrHideDialog(bool bDoHideIndicators) override;

    bool OnMouseAction(float x, float y, EUIMessages mouse_action) override;
    bool ScrollAt(const Fvector2& at, float by) override;
    bool OnKeyboardAction(int dik, EUIMessages keyboard_action) override;
    bool OnControllerAction(int axis, const ControllerAxisState& state, EUIMessages controller_action) override;

    bool StopAnyMove() override { return false; }
    bool NeedCursor() const override;
    bool PointsFreely() const override;

    void SetActiveSubdialog(const shared_str& section);
    // The same with its tab.
    void OpenTab(const shared_str& section);
    // The tab of a module's page; nothing where the page has the whole screen.
    void OpenModulePage();
    void Show_SecondTaskWnd(bool status);
    void Show_MapWnd(bool status);

    void SetActiveDialog(CUIWindow* wnd) { m_page = wnd; }
    CUIWindow* GetActiveDialog() const { return m_page; }
    pcstr GetActiveSection() const { return m_section.c_str(); }
    CUITabControl* GetTabControl() const { return m_tabs; }
    CUIPdaLayout* GetLayout() const { return m_layout; }

    // A stock section in the device's screen and out of it again; a layout shows the stock
    // sections through these, SetActiveSubdialog routes through the layout when it has the whole screen.
    void ShowStockSection(const shared_str& section);
    void HideStockSection();

    // The window is on the screen of the device in the player's hands, not over the frame.
    void SetOnDevice(bool on_device);
    // It is laid out for the glass of the device, a surface of 4:3 (UINarrowCanvas).
    bool Narrow() const { return m_narrow; }
    bool DrawnElsewhere() const override { return m_on_device; }
    bool HasCross() const override { return m_close != nullptr; }
    // The device face sub-rect inside the UI canvas, in 0..1 UV of $user$ui - the screen
    // shader maps its mesh UVs through this, so layout stays data (pda.xml vs pda_16.xml,
    // modded layouts) instead of being baked into the model.
    bool GetScreenRectUV(Fvector4& uv) const;

    pcstr GetDebugType() override { return "CUIPdaWnd"; }

private:
    void Build();
    void Clear();
    void LayFor(bool on_device);
    void InitClock(CUIXml& xml);
    void InitTabs(CUIXml& xml, CUIWindow& parent);
    void InitModulePage(CUIXml& xml);
    void AddModuleTab(CUIXml& xml, const shared_str& words);

    CUIPdaLayout* WholeLayout() const; // which has the screen instead of the tabs
    bool ShowsBareMap() const; // without the lists of the tasks
    bool IsTyping() const;
    CUIWindow* PageOf(const shared_str& section) const;
    void PutPageAway(CUIWindow* page);
    void ShowCaption();
    void ShowClock();
    void ShowGlass();
    void DrawHint();

    ui::Binder m_binder;

    CUIStatic* m_glass{}; // everything on the device's screen lies in it
    CUIShape* m_dark{}; // the glass that shows nothing
    CUIPdaNoise* m_torn{};
    CUIStatic* m_noise{}; // of the layout, over all
    CUIStatic* m_clock{};
    CUIStatic* m_date{};
    bool m_clock_with_date{}; // of the layouts of Shadow of Chernobyl
    CUIStatic* m_caption{};
    shared_str m_caption_words;
    CUITabControl* m_tabs{};
    CUI3tButton* m_close{};
    UIHint* m_hint{};

    CUIWindow* m_page{};
    shared_str m_section;

    // A module's own interface (XmsPda) and, when it is a page beside the others, the window it lies in.
    CUIPdaLayout* m_layout{};
    CUIWindow* m_module_page{};

    bool m_on_device{};
    bool m_narrow{};
    bool m_opened{};
    Fvector2 m_cursor{}; // where it stood in the frame before, for the stick of the device
    u32 m_cursor_frame{};
};
