// file:		UIustomSpin.cpp
// description:	base class for CSpinNum & CSpinText
// created:		15.06.2005
// author:		Serge Vynnychenko
// mail:		narrator@gsc-game.kiev.ua
//
// copyright 2005 GSC Game World

#include "pch.hpp"
#include "Buttons/UI3tButton.h"
#include "Windows/UIFrameLineWnd.h"
#include "Lines/UILines.h"
#include "UICustomSpin.h"
#include "TunedColor.h"

#include "XML/UITextureMaster.h"

namespace
{
struct SpinField
{
    float words_left, curve;
    u32 words, words_off, repeat_first, repeat_least, repeat_sooner, more;

    void Read(const Tuning::Section& in)
    {
        in(words_left, "words_left");
        in(curve, "curve", 0.f);
        ui::tuned::Color(in, words, "words");
        ui::tuned::Color(in, words_off, "words_off");
        in(repeat_first, "repeat_first");
        in(repeat_least, "repeat_least");
        in(repeat_sooner, "repeat_sooner", 0, repeat_least);
        in(more, "more");
    }
};
const Tuning::Table<SpinField> g_spin{"engine_spin_field"};

struct SpinLook
{
    shared_str frame, up, down;
    Fvector2 button;
    float height, words_short, button_right, up_top, down_gap;

    void Read(const Tuning::Section& in)
    {
        in(frame, "frame");
        in(up, "up");
        in(down, "down");
        in(button, "button");
        in(height, "height");
        in(words_short, "words_short");
        in(button_right, "button_right");
        in(up_top, "up_top");
        in(down_gap, "down_gap");
    }
};
const Tuning::Table<SpinLook> g_spin_look{"engine_spin_field_look"};
const Tuning::Table<SpinLook> g_spin_old_look{"engine_spin_field_old_look"};

bool has_button(const shared_str& picture)
{
    string256 name;
    strconcat(name, picture.c_str(), "_e");
    return CUITextureMaster::ItemExist(name);
}
} // namespace

CUICustomSpin::CUICustomSpin() : CUIWindow("CUICustomSpin")
{
    m_pFrameLine = xr_new<CUIFrameLineWnd>("Frameline");
    m_pBtnUp = xr_new<CUI3tButton>();
    m_pBtnDown = xr_new<CUI3tButton>();
    m_pLines = xr_new<CUILines>();
    m_pLines->SetOwner(this);

    m_pFrameLine->SetAutoDelete(true);
    m_pBtnUp->SetAutoDelete(true);
    m_pBtnDown->SetAutoDelete(true);

    AttachChild(m_pFrameLine);
    AttachChild(m_pBtnUp);
    AttachChild(m_pBtnDown);
    m_pLines->SetTextAlignment(CGameFont::alLeft);
    m_pLines->SetVTextAlignment(valCenter);
    m_pLines->SetFont(UI().Font().Usual());
    m_pLines->SetTextColor(g_spin->words);

    m_time_begin = 0;
    m_p_delay = g_spin->repeat_first;
    m_u_delay = 0;

    m_textColor[0] = g_spin->words;
    m_textColor[1] = g_spin->words_off;
}

CUICustomSpin::~CUICustomSpin() { xr_delete(m_pLines); }
void CUICustomSpin::InitSpin(Fvector2 pos, Fvector2 size)
{
    const SpinLook &look = *g_spin_look, &old = *g_spin_old_look;
    CUIWindow::SetWndPos(pos);
    CUIWindow::SetWndSize({ size.x, look.height });

    m_pFrameLine->SetWndPos({});
    m_pLines->m_wndPos.set({});

    for (const SpinLook* its : {&look, &old})
    {
        if (!m_pFrameLine->InitTexture(its->frame.c_str(), false))
            continue;
        m_pFrameLine->SetWndSize({ size.x, its->height });
        m_pLines->m_wndSize.set({ size.x - its->button.x - its->words_short, its->height });
        break;
    }

    if (const SpinLook* its = has_button(look.up) ? &look : has_button(old.up) ? &old : nullptr)
    {
        m_pBtnUp->InitButton({ size.x - its->button.x - its->button_right, its->up_top }, its->button);
        m_pBtnUp->InitTexture(its->up.c_str(), false);
    }

    if (const SpinLook* its = has_button(look.down) ? &look : has_button(old.down) ? &old : nullptr)
    {
        m_pBtnDown->InitButton({ size.x - its->button.x - its->button_right, its->button.y + its->down_gap }, its->button);
        m_pBtnDown->InitTexture(its->down.c_str(), false);
    }
}

void CUICustomSpin::SendMessage(CUIWindow* pWnd, s16 msg, void* pData)
{
    if (BUTTON_CLICKED == msg)
    {
        if (m_pBtnUp == pWnd)
        {
            OnBtnUpClick();
        }
        else if (m_pBtnDown == pWnd)
        {
            OnBtnDownClick();
        }
    }
}

void CUICustomSpin::Enable(bool status)
{
    CUIWindow::Enable(status);
    m_pBtnDown->Enable(status);
    m_pBtnUp->Enable(status);

    if (!status)
        m_pLines->SetTextColor(m_textColor[0]); // enabled color
    else
        m_pLines->SetTextColor(m_textColor[1]); // disabled color
}

void CUICustomSpin::OnBtnUpClick() { GetMessageTarget()->SendMessage(this, BUTTON_CLICKED); }
void CUICustomSpin::OnBtnDownClick() { GetMessageTarget()->SendMessage(this, BUTTON_CLICKED); }
void CUICustomSpin::Draw()
{
    const bool enabled = IsEnabled();
    m_pBtnUp->Enable(enabled && CanPressUp());
    m_pBtnDown->Enable(enabled && CanPressDown());
    m_pLines->SetTextColor(m_textColor[enabled ? 0 : 1]);

    CUIWindow::Draw();
    Fvector2 pos;
    GetAbsolutePos(pos);
    m_pLines->Draw(pos.x + g_spin->words_left, pos.y);
}

void CUICustomSpin::Update()
{
    CUIWindow::Update();
    if (!m_pBtnUp->CursorOverWindow())
        m_pBtnUp->SetButtonState(CUIButton::BUTTON_NORMAL);
    if (!m_pBtnDown->CursorOverWindow())
        m_pBtnDown->SetButtonState(CUIButton::BUTTON_NORMAL);

    if (CUIButton::BUTTON_PUSHED == m_pBtnUp->GetButtonState() && m_pBtnUp->CursorOverWindow())
    {
        if (m_time_begin < Device.dwTimeContinual - m_p_delay)
        {
            m_time_begin = Device.dwTimeContinual;
            float tmp = float(m_u_delay);
            float step = powf(tmp, g_spin->curve);
            while (tmp > 0)
            {
                IncVal();
                tmp -= step;
            };

            m_u_delay += g_spin->more;

            if (m_p_delay > g_spin->repeat_least)
                m_p_delay -= g_spin->repeat_sooner;
        }
    }
    else if (CUIButton::BUTTON_PUSHED == m_pBtnDown->GetButtonState() && m_pBtnDown->CursorOverWindow())
    {
        if (m_time_begin < Device.dwTimeContinual - m_p_delay)
        {
            m_time_begin = Device.dwTimeContinual;
            float tmp = float(m_u_delay);
            float step = powf(tmp, g_spin->curve);
            while (tmp > 0)
            {
                DecVal();
                tmp -= step;
            };

            m_u_delay += g_spin->more;

            if (m_p_delay > g_spin->repeat_least)
                m_p_delay -= g_spin->repeat_sooner;
        }
    }
    else
    {
        m_p_delay = g_spin->repeat_first;
        m_u_delay = 0;
        m_time_begin = 0;
    }
}

LPCSTR CUICustomSpin::GetText() { return m_pLines->GetText(); }
void CUICustomSpin::SetTextColor(u32 color) { Change(m_textColor[0], color); }
void CUICustomSpin::SetTextColorD(u32 color) { Change(m_textColor[1], color); }
