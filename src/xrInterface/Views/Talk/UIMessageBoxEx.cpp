// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Talk/UIMessageBoxEx.h"

#include "xrUICore/MessageBox/UIMessageBox.h"
#include "xrUICore/UIMessages.h"

CUIMessageBoxEx::CUIMessageBoxEx() : CUIDialogWnd(CUIMessageBoxEx::GetDebugType())
{
    m_pMessageBox = xr_new<CUIMessageBox>();
    m_pMessageBox->SetWindowName("msg_box");
    AttachChild(m_pMessageBox);
}

CUIMessageBoxEx::~CUIMessageBoxEx() { xr_delete(m_pMessageBox); }

bool CUIMessageBoxEx::InitMessageBox(LPCSTR xml_template)
{
    if (!m_pMessageBox->InitMessageBox(xml_template))
        return false;

    SetWndPos({0.f, 0.f});
    Fit();

    AddCallback(m_pMessageBox, MESSAGE_BOX_YES_CLICKED, MakeDelegate<&CUIMessageBoxEx::OnOKClicked>(this));
    const CUIMessageBox::E_MESSAGEBOX_STYLE style = m_pMessageBox->GetBoxStyle();
    if (style == CUIMessageBox::MESSAGEBOX_YES_NO || style == CUIMessageBox::MESSAGEBOX_QUIT_WINDOWS ||
        style == CUIMessageBox::MESSAGEBOX_QUIT_GAME)
        AddCallback(m_pMessageBox, MESSAGE_BOX_NO_CLICKED, MakeDelegate<&CUIMessageBoxEx::OnNOClicked>(this));

    return true;
}

void CUIMessageBoxEx::Fit()
{
    const Fvector2 at = GetWndPos();
    const Fvector2 in = m_pMessageBox->GetWndPos();
    SetWndPos({at.x + in.x, at.y + in.y});
    m_pMessageBox->SetWndPos({0.f, 0.f});
    SetWndSize(m_pMessageBox->GetWndSize());
}

void CUIMessageBoxEx::OnOKClicked(CUIWindow* w, void* d)
{
    if (!func_on_ok.empty())
        func_on_ok(w, d);
}

void CUIMessageBoxEx::OnNOClicked(CUIWindow* w, void* d)
{
    if (!func_on_no.empty())
        func_on_no(w, d);
}

CUIWindow* CUIMessageBoxEx::PadEntry() { return m_pMessageBox->FirstAnswer(); }

void CUIMessageBoxEx::SetText(LPCSTR text)
{
    m_pMessageBox->SetText(text);
    Fit();
}

void CUIMessageBoxEx::SendMessage(CUIWindow* pWnd, s16 msg, void* pData)
{
    CUIWndCallback::OnEvent(pWnd, msg, pData);
    if (pWnd != m_pMessageBox)
        return;

    switch (msg)
    {
    case MESSAGE_BOX_OK_CLICKED:
    case MESSAGE_BOX_YES_CLICKED:
    case MESSAGE_BOX_NO_CLICKED:
    case MESSAGE_BOX_CANCEL_CLICKED:
    case MESSAGE_BOX_QUIT_WIN_CLICKED:
    case MESSAGE_BOX_QUIT_GAME_CLICKED: HideDialog(); break;
    default: break;
    }

    if (GetMessageTarget())
        GetMessageTarget()->SendMessage(this, msg, pData);
}

LPCSTR CUIMessageBoxEx::GetHost() { return m_pMessageBox->GetHost(); }
LPCSTR CUIMessageBoxEx::GetPassword() { return m_pMessageBox->GetPassword(); }
