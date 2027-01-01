#pragma once
#include "xrUICore/Windows/UIWindow.h"
#include "xrCore/Tuning.h"

class CUI3tButton;
class CUIScrollBox;
class CUIFrameLineWnd;

struct ScrollBarData
{
    s32 page;
    float screen_steps, held_within;

    void Read(const Tuning::Section& in)
    {
        in(page, "page");
        in(screen_steps, "screen_steps", 1.f);
        in(held_within, "held_within");
    }
};
inline const Tuning::Table<ScrollBarData> g_scroll_bar{"engine_scroll_bar"};

class CUIScrollBar : public CUIWindow
{
private:
    using inherited = CUIWindow;

protected:
    CUI3tButton* m_DecButton;
    CUI3tButton* m_IncButton;
    CUIScrollBox* m_ScrollBox;
    CUIFrameLineWnd* m_FrameBackground;

    float m_hold_delay;
    int m_iScrollPos{};

    int m_iStepSize{ 1 };

    int m_iMinPos{ 1 };
    int m_iMaxPos{ 1 };

    int m_iPageSize{ 1 };

    int m_ScrollWorkArea;
    bool m_b_enabled{ true };
    bool m_bIsHorizontal{ false };

    u8 m_mouse_state{};

    bool ScrollInc(bool by_scrollbox = false);
    bool ScrollDec(bool by_scrollbox = false);
    virtual void UpdateScrollBar();

    u32 ScrollSize() const { return _max(1, m_iMaxPos - m_iMinPos - m_iPageSize + 1); }
    virtual void ClampByViewRect();
    virtual void SetPosScrollFromView(float view_pos, float view_size, float view_offs);
    int PosViewFromScroll(int view_size, int view_offs) const;
    void SetScrollPosClamped(int iPos);

    bool IsRelevant() const;

public:
    CUIScrollBar();

    void SetEnabled(bool b)
    {
        m_b_enabled = b;
        if (!m_b_enabled)
            Show(m_b_enabled);
    }
    bool GetEnabled() const { return m_b_enabled; }
    void Show(bool b) override;
    void Enable(bool b) override;
    virtual bool InitScrollBar(Fvector2 pos, float length, bool bIsHorizontal, cpcstr profile = "default");

    void SendMessage(CUIWindow* pWnd, s16 msg, void* pData) override;
    bool OnMouseAction(float x, float y, EUIMessages mouse_action) override;
    bool OnMouseDown(int mouse_btn) override;
    virtual bool OnMouseDownEx();
    void OnMouseUp(int mouse_btn) override;
    bool OnKeyboardAction(int dik, EUIMessages keyboard_action) override;


    void SetWidth(float width) override;
    void SetHeight(float height) override;

    void Reset() override;
    void Refresh();
    void SetStepSize(int step);
    IC int GetStepSize() const { return m_iStepSize; }
    void SetRange(int iMin, int iMax);
    void GetRange(int& iMin, int& iMax) const
    {
        iMin = m_iMinPos;
        iMax = m_iMaxPos;
    }
    int GetMaxRange() const { return m_iMaxPos; }
    int GetMinRange() const { return m_iMinPos; }
    void SetPageSize(int iPage)
    {
        m_iPageSize = _max(0, iPage);
        UpdateScrollBar();
    }
    int GetPageSize() const { return m_iPageSize; }
    void SetScrollPos(int iPos)
    {
        SetScrollPosClamped(iPos);
        UpdateScrollBar();
    }
    int GetScrollPos() const { return _max(m_iMinPos, m_iScrollPos); }
    void TryScrollInc(bool by_scrollbox = false);
    void TryScrollDec(bool by_scrollbox = false);

    pcstr GetDebugType() override { return "CUIScrollBar"; }
    void FillDebugInfo() override;
};
