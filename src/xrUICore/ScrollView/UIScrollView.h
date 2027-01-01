#pragma once
#include "xrUICore/ScrollBar/UIScrollBar.h"
#include "xrUICore/Windows/UIWindow.h"
#include "xrUICore/Callbacks/UIWndCallback.h"

class CUIScrollBar;
class CUIFixedScrollBar;

class CUIScrollView : public CUIWindow, public CUIWndCallback
{
    using inherited = CUIWindow;
    friend class CUIXmlInitBase; // for init
protected:
    enum : u16
    {
        eVertFlip = (1 << 0),
        eNeedRecalc = (1 << 1),
        eFixedScrollBar = (1 << 2),
        eItemsSelectabe = (1 << 3),
        eInverseDir = (1 << 4) /*,eMultiSelect=(1<<5)*/,
        // the bar keeps the range but is never drawn: the owner draws its own (CUIShapeScrollView)
        eHiddenScrollBar = (1 << 6),
        // the focus passes over the rows and only a press chooses one
        eChosenByPress = (1 << 7)
    };
    CUIScrollBar* m_VScrollBar{};
    CUIWindow* m_pad{};

    float m_rightIndent{};
    float m_leftIndent{};
    float m_upIndent{};
    float m_downIndent{};

    float m_vertInterval{};
    u32 m_columns{1};

    Flags16 m_flags{};
    shared_str m_scrollbar_profile;
    Ivector2 m_visible_rgn{ -1, -1 };

    // The rows are laid out anew before they are drawn.
    void Recalc()
    {
        m_flags.set(eNeedRecalc, true);
        Stale();
    }
    virtual void RecalcSize();
    void UpdateScroll();
    void OnScrollV(CUIWindow*, void*);
    void SetRightIndention(float val);
    void SetLeftIndention(float val);
    void SetUpIndention(float val);
    void SetDownIndention(float val);
    void SetVertFlip(bool val) { m_flags.set(eVertFlip, val); }

public:
    CUIScrollView();
    CUIScrollView(CUIScrollBar* scroll_bar);
    ~CUIScrollView() override;
    void InitScrollView(); // need parent to be initialized
    void SendMessage(CUIWindow* pWnd, s16 msg, void* pData = nullptr) override;
    bool OnMouseAction(float x, float y, EUIMessages mouse_action) override;
    bool ScrollAt(const Fvector2& at, float by) override;
    // How far it is scrolled, with the part of a unit that the bar does not keep.
    [[nodiscard]] float Scrolled() const { return -m_pad->GetWndPos().y; }
    void Draw() override;
    void Update() override;
    // The bar follows a window that gives the view another height while it is open.
    void SetHeight(float height) override
    {
        if (fsimilar(height, GetHeight()))
            return;
        inherited::SetHeight(height);
        Recalc();
    }
    void AddWindow(CUIWindow* pWnd, bool auto_delete);
    void RemoveWindow(CUIWindow* pWnd);
    void Clear();
    void ScrollToBegin();
    void ScrollToEnd();
    void ScrollToWindow(CUIWindow* pWnd, float center_y_ratio = 0.5f);
    bool Scrolls() const override { return true; }
    void Reveal(const CUIWindow& inner) override;
    bool GetVertFlip() const { return !!m_flags.test(eVertFlip); }
    bool ChosenByPress() const { return !!m_flags.test(eChosenByPress); }
    bool Empty() const { return m_pad->GetChildWndList().empty(); }

    [[nodiscard]]
    u32 GetSize() const;

    WINDOW_LIST& Items() { return m_pad->GetChildWndList(); }
    CUIWindow* GetItem(u32 idx);
    void SetFixedScrollBar(bool b);
    float GetDesiredChildWidth() const;
    virtual void SetSelected(CUIWindow*);
    bool SelectFirst();
    CUIWindow* GetSelected();
    Fvector2 GetPadSize();
    void ForceUpdate();
    int GetMinScrollPos() const;
    int GetMaxScrollPos() const;
    int GetCurrentScrollPos() const;
    void SetScrollPos(int value);
    void SetScrollBarProfile(LPCSTR profile);
    IC bool NeedShowScrollBar() const; // no comment
    void SetScrollBarHidden(bool hidden);
    float GetHorizIndent() const; // left + right indent
    float GetVertIndent() const; // top + bottom indent
    void UpdateChildrenLenght(); // set default width for all children
    float Scroll2ViewV() const; // calculate scale for scroll position
    CUIScrollBar* ScrollBar() { return m_VScrollBar; }

    pcstr GetDebugType() override { return "CUIScrollView"; }
    void FillDebugInfo() override;

    using cmp_function = Delegate<bool(CUIWindow*, CUIWindow*)>;
    cmp_function m_sort_function;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CUIWindow);
};

#define ADD_TEXT_TO_VIEW3(txt, st, view)              \
    st = xr_new<CUIStatic>("Text");                   \
    st->SetFont(UI().Font().Usual());                 \
    st->SetText(txt);                                 \
    st->SetTextComplexMode(true);                     \
    st->SetWidth(view->GetDesiredChildWidth());       \
    st->AdjustHeightToText();                         \
    view->AddWindow(st, true)

#define ADD_TEXT_TO_VIEW2(txt, view) \
    CUIStatic* pSt;                 \
    ADD_TEXT_TO_VIEW3(txt, pSt, view)
