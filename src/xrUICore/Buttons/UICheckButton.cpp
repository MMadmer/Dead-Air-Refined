// UICheckButton.cpp: класс кнопки, имеющей 2 состояния:
// с галочкой и без
//////////////////////////////////////////////////////////////////////

#include "pch.hpp"
#include "UICheckButton.h"
#include "Hint/UIHint.h"
#include "xrEngine/xr_input.h"
#include "Static/UIShape.h"
#include "xrCore/Tuning.h"

namespace
{
struct TickBox
{
    float tick, words;

    void Read(const Tuning::Section& in)
    {
        in(tick, "tick");
        in(words, "words");
    }
};
const Tuning::Table<TickBox> g_tick_box{"engine_tick_box"};
} // namespace

CUICheckButton::CUICheckButton()
{
    TextItemControl()->SetTextAlignment(CGameFont::alLeft);
    SetButtonAsSwitch(true);
    m_pDependControl = nullptr;
}

void CUICheckButton::SetDependControl(CUIWindow* pWnd)
{
    m_pDependControl = pWnd;
    OnButtonState();
}

void CUICheckButton::Draw()
{
    inherited::Draw();
    if (!m_has_mark || !GetCheck() || !IsShown())
        return;
    // the tick in the box at the left of the button, square on screen
    Frect rect;
    GetAbsoluteRect(rect);
    const float side = rect.height() * g_tick_box->tick;
    const float w = side * UI().get_current_kx();
    const float box = std::min(rect.width(), rect.height() * UI().get_current_kx());
    const float x = rect.lt.x + (box - w) * 0.5f;
    const float y = rect.lt.y + (rect.height() - side) * 0.5f;
    UIShape::Draw(Frect().set(x, y, x + w, y + side), m_mark);
}

void CUICheckButton::ShapeRect(Frect& rect) const
{
    inherited::ShapeRect(rect);
    rect.rb.x = rect.lt.x + std::min(rect.width(), rect.height() * UI().get_current_kx());
}

void CUICheckButton::OnButtonState()
{
    if (m_pDependControl)
        m_pDependControl->Enable(GetCheck());
}

void CUICheckButton::ShowOptValue()
{
    SetCheck(GetOptBoolValue());
}

void CUICheckButton::SetDefaultOptValue()
{
    const pcstr value = GetOptDefault();
    if (!value)
        return;

    SetCheck(0 == xr_strcmp(value, "on") || 0 == xr_strcmp(value, "true") || atoi(value));
    OnChangedOptValue();
}

void CUICheckButton::SaveOptValue()
{
    CUIOptionsItem::SaveOptValue();
    SaveOptBoolValue(GetCheck());
}

void CUICheckButton::SaveBackUpOptValue()
{
    m_opt_backup_value = GetCheck();
}

bool CUICheckButton::IsChangedOptValue() const { return m_opt_backup_value != GetCheck(); }
void CUICheckButton::UndoOptValue()
{
    SetCheck(m_opt_backup_value);
    CUIOptionsItem::UndoOptValue();
}

void CUICheckButton::InitCheckButton(Fvector2 pos, Fvector2 size, LPCSTR texture_name)
{
    InitButton(pos, size);
    // a skinned box draws its own frame and tick: the old texture would lie beside them
    if (GetShapeSkin())
    {
        TextItemControl()->m_wndPos.set(pos);
        TextItemControl()->m_wndSize.set(size);
        if (!m_has_mark)
            if (const SUIShapeSkin* const mark = UITheme::Skin("check_mark"))
                SetCheckMark(mark->looks[SUIShapeSkin::Normal]);
        // The words stand beside the box unless the layout gives them a place.
        if (const Fvector2 offset = TextItemControl()->GetTextOffset(); fis_zero(offset.x))
            TextItemControl()->SetTextOffset({size.y * UI().get_current_kx() * g_tick_box->words, offset.y});
        return;
    }
    InitTexture2(texture_name);
    TextItemControl()->m_wndPos.set(pos);
    TextItemControl()->m_wndSize.set(
        Fvector2().set(size.x, m_background->Get(S_Enabled)->GetStaticItem()->GetSize().y));
}

void CUICheckButton::InitTexture2(LPCSTR texture_name)
{
    CUI3tButton::InitTexture(texture_name); // "ui_checker"
    Frect r = m_background->Get(S_Enabled)->GetStaticItem()->GetTextureRect();
    if (GetShapeSkin() && !m_has_mark)
        if (const SUIShapeSkin* mark = UITheme::Skin("check_mark"))
            SetCheckMark(mark->looks[SUIShapeSkin::Normal]);
    const Fvector2 offset = TextItemControl()->GetTextOffset();
    TextItemControl()->SetTextOffset({offset.x + r.width(), offset.y});
}

bool CUICheckButton::OnMouseDown(int mouse_btn)
{
    if (mouse_btn == MOUSE_1)
    {
        if (GetButtonState() == BUTTON_NORMAL)
        {
            SetButtonState(BUTTON_PUSHED);
            GetMessageTarget()->SendMessage(this, CHECK_BUTTON_SET, nullptr);
        }
        else
        {
            SetButtonState(BUTTON_NORMAL);
            GetMessageTarget()->SendMessage(this, CHECK_BUTTON_RESET, nullptr);
        }
    }
    GetMessageTarget()->SendMessage(this, BUTTON_CLICKED, nullptr);
    OnChangedOptValue();
    return true;
}

bool CUICheckButton::OnMouseAction(float x, float y, EUIMessages mouse_action)
{
    return CUIWindow::OnMouseAction(x, y, mouse_action);
}

xr_string CUICheckButton::SpokenValue() const
{
    return StringTable().translate(GetCheck() ? "st_narrator_on" : "st_narrator_off").c_str();
}
