#pragma once
#include "xrUICore/Windows/UIFrameWindow.h"
#include "xrCore/Tuning.h"

class CUIStatic;
class CUIFrameLineWnd;

class CUIButtonHint final : public CUIFrameWindow
{
    CUIWindow* m_ownerWnd{};

    CUIStatic* m_text;
    CUIFrameLineWnd* m_border{};

    bool m_enabledOnFrame{};
    // The last frame the owner asked for the hint.
    u32 m_ownerDrawFrame{};
    UISurface m_surface;

public:
    CUIButtonHint();

    CUIWindow* Owner() const { return m_ownerWnd; }
    // The window goes away: no hint is its own any more.
    static void Forget(const CUIWindow* owner);
    // Free to take: nobody holds it, or the holder has stopped asking. A window hidden or closed
    // under the cursor never loses focus, so it would never discard the hint and would block every
    // other one.
    bool Vacant() const;
    void Discard() { m_ownerWnd = nullptr; }
    void OnRender();
    // The owner asks for its hint in this frame.
    void Draw_();
    void SetHintText(CUIWindow* w, LPCSTR text);
    // the text for the owner, beside the cursor and within the screen
    void ShowFor(CUIWindow* owner, pcstr text);

    pcstr GetDebugType() override { return "CUIButtonHint"; }
};

struct ButtonHint
{
    u32 after;
    float lower, wider, width_least, higher;

    void Read(const Tuning::Section& in)
    {
        in(after, "after");
        in(lower, "lower");
        in(wider, "wider");
        in(width_least, "width_least");
        in(higher, "higher");
    }
};
inline const Tuning::Table<ButtonHint> g_button_hint{"engine_button_hint"};

extern CUIButtonHint* g_btnHint;
extern CUIButtonHint* g_statHint;
