#pragma once
#include "UIDialogWnd.h"
#include "xrUICore/UIMessages.h"

class CUIWindow;

class CInventoryOwner;
class CUIFrameLineWnd;
class CUI3tButton;
class CUITabControl;
class CUIStatic;
class CUIXml;
class CUIFrameWindow;
class UIHint;

class CUIMapWnd;
class CUITaskWnd;
class CUIFactionWarWnd;
class CUIActorInfoWnd;
class CUIRankingWnd;
class CUILogsWnd;
class CUIAnimatedStatic;
class UIHint;
class CUIPdaLayout;

namespace XMS
{
struct Module;
}

class CUIPdaWnd final : public CUIDialogWnd
{
    using inherited = CUIDialogWnd;

protected:
    CUITabControl* UITabControl;
    CUI3tButton* m_btn_close;

    CUIStatic* UIMainPdaFrame;
    CUIStatic* UINoice;

    CUIStatic* m_caption;
    shared_str m_caption_const;
    CUIStatic* m_clock;

    // Текущий активный диалог
    CUIWindow* m_pActiveDialog;
    shared_str m_sActiveSection;

    UIHint* m_hint_wnd;

    // A module's own interface (XmsPda); null = the stock tabs. The device, the hint and the
    // stock sections stay this window's.
    CUIPdaLayout* m_layout{};
    void BuildLayout(const XMS::Module& owner);

public:
    // Поддиалоги PDA
    CUIMapWnd* pUIMapWnd;
    CUITaskWnd* pUITaskWnd;
    CUIFactionWarWnd* pUIFactionWarWnd;
    CUIActorInfoWnd* pUIActorInfo;
    CUIRankingWnd* pUIRankingWnd;
    CUILogsWnd* pUILogsWnd;

    void Reset() override;

public:
    CUIPdaWnd();
    ~CUIPdaWnd() override;

    virtual void Init();

    void SendMessage(CUIWindow* pWnd, s16 msg, void* pData = nullptr) override;

    void Draw() override;
    void Update() override;
    void Show(bool status) override;
    // 3D PDA: in the 3D mode these ARE the toggle - the window is the source of truth,
    // and every entry point (the P key's Lua handler calls ShowDialog straight on this
    // window) lands here. Without the override the call was a silent no-op on the
    // already-shown window and the key went dead.
    void ShowDialog(bool bDoHideIndicators) override;
    void HideDialog() override;
    // The base goes straight to the dialog holder, which a 3D PDA shown render-only does not
    // have: a tutorial step closing an open 3D PDA (CUISequenceSimpleItem::Start) crashed on it.
    void ShowOrHideDialog(bool bDoHideIndicators) override;
    // Feeds the joystick accumulator in the focused stage; always returns true because
    // StopAnyMove() == false.
    bool OnMouseAction(float x, float y, EUIMessages mouse_action) override;
    bool OnKeyboardAction(int dik, EUIMessages keyboard_action) override;
    bool OnControllerAction(int axis, const ControllerAxisState& state, EUIMessages controller_action) override;

    UIHint* get_hint_wnd() const { return m_hint_wnd; }
    void DrawHint();

    void SetActiveCaption();
    void SetCaption(pcstr text);
    void Show_SecondTaskWnd(bool status);
    void Show_MapWnd(bool status);
    void Show_ContactsWnd(bool status);

    void SetActiveDialog(CUIWindow* wnd) { m_pActiveDialog = wnd; }
    CUIWindow* GetActiveDialog() const { return m_pActiveDialog; }
    pcstr GetActiveSection() const { return m_sActiveSection.c_str(); }
    void SetActiveSubdialog(const shared_str& section);
    CUITabControl* GetTabControl() const { return UITabControl; }
    CUIPdaLayout* GetLayout() const { return m_layout; }
    // A stock section in the device's screen and out of it again; a layout shows the stock
    // sections through these, SetActiveSubdialog routes through the layout when there is one.
    void ShowStockSection(const shared_str& section);
    void HideStockSection();

    bool StopAnyMove() override { return false; }
    bool NeedCursor() const override;
    void PadHints(xr_vector<SPadHint>& hints) const override;
    void UpdatePda();
    void UpdateRankingWnd();

    // 3D PDA. The RT pass raises the in-pass flag, draws this dialog into $user$ui and
    // stamps the frame; the ordinary fullscreen Draw() then suppresses itself for the rest
    // of the same frame. The guard means "rasterized to RT THIS frame", never "3D enabled" -
    // a frame without the RT pass falls back to the plain 2D dialog by construction.
    void MarkRasterizedToRT();
    void SetInRTPass(bool b) { m_in_rt_pass = b; }
    bool RasterizedToRT() const;
    // The device face sub-rect inside the UI canvas, in 0..1 UV of $user$ui - the screen
    // shader maps its mesh UVs through this, so layout stays data (pda.xml vs pda_16.xml,
    // modded layouts) instead of being baked into the model.
    bool GetScreenRectUV(Fvector4& uv) const;

private:
    u32 m_rt_frame = u32(-1);
    bool m_in_rt_pass = false;

public:

    pcstr GetDebugType() override { return "CUIPdaWnd"; }
};
