#include "pch.hpp"
#include "UIBtnHint.h"
#include "Static/UIStatic.h"
#include "Windows/UIFrameLineWnd.h"
#include "XML/UIXmlInitBase.h"
#include "Cursor/UICursor.h"

CUIButtonHint* g_btnHint = nullptr;
CUIButtonHint* g_statHint = nullptr;

CUIButtonHint::CUIButtonHint() : CUIFrameWindow(CUIButtonHint::GetDebugType())
{
    CUIXml uiXml;
    uiXml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "hint_item.xml");

    if (uiXml.NavigateToNode("button_hint:texture")) // COP
        CUIXmlInitBase::InitFrameWindow(uiXml, "button_hint", 0, this);
    else // CS
    {
        CUIXmlInitBase::InitWindow(uiXml, "button_hint", 0, this);

        m_border = xr_new<CUIFrameLineWnd>("Border");
        m_border->SetAutoDelete(true);
        AttachChild(m_border);
        CUIXmlInitBase::InitFrameLine(uiXml, "button_hint:frame_line", 0, m_border);
    }

    m_text = xr_new<CUIStatic>("Text");
    m_text->SetAutoDelete(true);
    CUIWindow::AttachChild(m_text);
    CUIXmlInitBase::InitStatic(uiXml, "button_hint:description", 0, m_text);
}

void CUIButtonHint::Forget(const CUIWindow* owner)
{
    for (CUIButtonHint* hint : {g_btnHint, g_statHint})
        if (hint && hint->m_ownerWnd == owner)
            hint->Discard();
}

bool CUIButtonHint::Vacant() const { return !m_ownerWnd || Device.dwFrame > m_ownerDrawFrame + 1; }

void CUIButtonHint::Draw_()
{
    m_enabledOnFrame = true;
    m_ownerDrawFrame = Device.dwFrame;
}

void CUIButtonHint::OnRender()
{
    if (m_enabledOnFrame)
    {
        m_text->Update();

        const u32 color = color_rgba(255, 255, 255, color_get_A(m_text->GetTextColor()));

        if (m_border)
            m_border->SetTextureColor(color);
        else
            SetTextureColor(color);

        SetScale(UI().Space());
        m_surface.Show(*this);
        m_enabledOnFrame = false;
    }
}

void CUIButtonHint::ShowFor(CUIWindow* owner, pcstr text)
{
    SetHintText(owner, text);

    const auto inside = [](const Frect& outer, const Frect& r)
    { return outer.lt.x < r.lt.x && outer.rb.x > r.rb.x && outer.lt.y < r.lt.y && outer.rb.y > r.rb.y; };
    const Fvector2 cursor = GetUICursor().GetCursorPosition();
    const Frect screen = UI().Room();

    // above and right of the cursor, else left of it, else below, else right and lower still
    Frect r;
    r.set(0.0f, 0.0f, GetWidth(), GetHeight());
    r.add(cursor.x, cursor.y);
    r.sub(0.0f, r.height());
    if (!inside(screen, r))
        r.sub(r.width(), 0.0f);
    if (!inside(screen, r))
        r.add(0.0f, r.height());
    if (!inside(screen, r))
        r.add(r.width(), g_button_hint->lower);
    SetWndPos(r.lt);
}

void CUIButtonHint::SetHintText(CUIWindow* w, LPCSTR text)
{
    m_ownerWnd = w;
    m_ownerDrawFrame = Device.dwFrame;
    m_text->SetTextST(text);

    if (m_border)
    {
        m_text->AdjustWidthToText();
        const float hh = _max(m_text->GetWidth() + g_button_hint->wider, g_button_hint->width_least);
        SetWidth(hh);
        m_border->SetWidth(hh); // XXX: CUIFrameLineWnd ignores this. Fix
    }
    else
    {
        m_text->AdjustHeightToText();

        const Fvector2 new_size
        {
            GetWndSize().x,
            m_text->GetWndSize().y + g_button_hint->higher
        };

        SetWndSize(new_size);
    }

    m_text->ResetColorAnimation();
}
