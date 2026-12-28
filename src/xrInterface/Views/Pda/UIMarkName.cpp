// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Pda/UIMarkName.h"

#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/Buttons/UI3tButton.h"
#include "xrUICore/EditBox/UIEditBox.h"
#include "xrUICore/Static/UIPadGlyph.h"
#include "xrUICore/XML/xrUIXmlParser.h"

CUIMarkName::CUIMarkName() : CUIWindow("mark_name")
{
    CUIXml xml;
    xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "pda_mark_name.xml");
    CUIXmlInit::InitWindow(xml, "mark_name", 0, this);
    m_name = UIHelper::CreateEditBox(xml, "mark_name:name", this);
    m_accept = UIHelper::Create3tButton(xml, "mark_name:btn_accept", this);
    m_cancel = UIHelper::Create3tButton(xml, "mark_name:btn_cancel", this);
    inherited::Show(false);
}

void CUIMarkName::Open(const ui::MarkId mark, const shared_str& words)
{
    m_mark = mark;
    SetWndPos({(GetParent()->GetWidth() - GetWidth()) * 0.5f, (GetParent()->GetHeight() - GetHeight()) * 0.5f});
    Show(true);
    GetParent()->SetCapture(this, true);
    GetParent()->SetKeyboardCapture(this, true);
    UI().Focus().LockToWindow(this);
    m_name->SetText(StringTable().translate(words).c_str());
    m_name->CaptureFocus(true);
}

void CUIMarkName::Close()
{
    if (!IsShown())
        return;
    m_name->CaptureFocus(false);
    if (GetParent()->GetMouseCapturer() == this)
        GetParent()->SetCapture(this, false);
    if (GetParent()->GetKeyboardCapturer() == this)
        GetParent()->SetKeyboardCapture(this, false);
    if (UI().Focus().GetLocker() == this)
        UI().Focus().Unlock();
    Show(false);
}

void CUIMarkName::Accept()
{
    const shared_str words = m_name->GetText();
    if (words.size())
    {
        ui::map().rename(m_mark, words);
        ui::map().Expire();
    }
    Close();
}

bool CUIMarkName::OnKeyboardAction(const int dik, const EUIMessages keyboard_action)
{
    if (keyboard_action == WINDOW_KEY_PRESSED &&
        (dik == SDL_SCANCODE_ESCAPE || (UIPadGlyph::InUse() && IsBinded(kUI_BACK, dik, EKeyContext::UI))))
    {
        Close();
        return true;
    }
    inherited::OnKeyboardAction(dik, keyboard_action);
    return true;
}

void CUIMarkName::SendMessage(CUIWindow* pWnd, const s16 msg, void* pData)
{
    if ((pWnd == m_name && msg == EDIT_TEXT_COMMIT) || (pWnd == m_accept && msg == BUTTON_CLICKED))
        Accept();
    else if (pWnd == m_cancel && msg == BUTTON_CLICKED)
        Close();
    else
        inherited::SendMessage(pWnd, msg, pData);
}
