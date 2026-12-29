// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Services/UIFirstChoicesWnd.h"

#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrInterface/Views/Services/ServiceParts.h"
#include "xrUICore/Buttons/UIButton.h"
#include "xrUICore/Buttons/UICheckButton.h"
#include "xrUICore/Options/UIOptionsManager.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/XML/xrUIXmlParser.h"

int g_first_choices = 0;

namespace
{
constexpr pcstr choices_group = "first_choices"; // of the checks in the layout
}

CUIFirstChoicesWnd::CUIFirstChoicesWnd() : CUIDialogWnd(CUIFirstChoicesWnd::GetDebugType())
{
    m_bWorkInPause = true;
    StayAwake(true);
}

bool CUIFirstChoicesWnd::Init()
{
    CUIXml xml;
    if (!xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "ui_first_choices.xml", false))
        return false;

    CUIXmlInit::InitWindow(xml, "main", 0, this);
    UIHelper::CreateStatic(xml, "main:caption", this, false);
    for (int i = 0;; ++i)
    {
        string64 node;
        xr_sprintf(node, "main:choice_%d", i);
        CUICheckButton* const choice = UIHelper::CreateCheck(xml, node, this, false);
        if (!choice)
            break;
        Register(choice);
        AddCallback(choice, BUTTON_CLICKED, MakeDelegate<&CUIFirstChoicesWnd::OnChoice>(this));
        m_choices.push_back(choice);
    }
    m_done = ServiceParts::CreateButton(xml, "main:done", this);
    if (m_choices.empty() || !m_done)
        return false;
    Register(m_done);
    AddCallback(m_done, BUTTON_CLICKED, MakeDelegate<&CUIFirstChoicesWnd::OnDone>(this));
    return true;
}

void CUIFirstChoicesWnd::Show(bool status)
{
    inherited::Show(status);
    if (!status)
        return;
    CUIOptionsManager* const options = CUIOptionsItem::GetOptionsManager();
    options->SetCurrentValues(choices_group);
    options->SaveBackupValues(choices_group);
}

void CUIFirstChoicesWnd::SendMessage(CUIWindow* window, s16 message, void* data)
{
    CUIWndCallback::OnEvent(window, message, data);
    inherited::SendMessage(window, message, data);
}

bool CUIFirstChoicesWnd::OnKeyboardAction(int dik, EUIMessages keyboardAction)
{
    if (keyboardAction == WINDOW_KEY_PRESSED && (IsBinded(kQUIT, dik) || IsBinded(kUI_BACK, dik, EKeyContext::UI)))
    {
        OnDone(nullptr, nullptr);
        return true;
    }
    return inherited::OnKeyboardAction(dik, keyboardAction);
}

CUIWindow* CUIFirstChoicesWnd::PadEntry() { return m_choices.front(); }

void CUIFirstChoicesWnd::OnChoice(CUIWindow*, void*)
{
    CUIOptionsManager* const options = CUIOptionsItem::GetOptionsManager();
    options->SaveValues(choices_group);
    options->SaveBackupValues(choices_group); // only what differs from it is saved the next time
}

void CUIFirstChoicesWnd::OnDone(CUIWindow*, void*)
{
    HideDialog();
    if (done)
        done();
}
