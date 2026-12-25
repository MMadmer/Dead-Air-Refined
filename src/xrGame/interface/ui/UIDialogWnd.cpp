#include "StdAfx.h"
#include "interface/ui/UIDialogWnd.h"

CUIDialogWnd::CUIDialogWnd(pcstr window_name) : CUIWindow(window_name)
{
    m_pParentHolder = nullptr;
    m_bWorkInPause = false;
    m_bShowMe = false;
}

CUIDialogWnd::~CUIDialogWnd()
{
    // A window may die while a holder still lists it: Lua frees script windows at its GC and at the script engine
    // restart of a load, shown or not, and a holder kept the freed pointer for its next frame.
    SetHolder(nullptr);
    CDialogHolder::OnDialogDestroyed(this);
}

void CUIDialogWnd::SetHolder(CDialogHolder* h)
{
    if (m_pParentHolder == h)
        return;

    if (m_pParentHolder)
    {
        auto& linked = m_pParentHolder->m_linked_dialogs;
        const auto it = std::find(linked.begin(), linked.end(), this);
        if (it != linked.end())
            linked.erase(it);
    }

    m_pParentHolder = h;

    if (h)
        h->m_linked_dialogs.push_back(this);
}

void CUIDialogWnd::Show(bool status)
{
    inherited::Show(status);

    if (status)
        ResetAll();
}

bool CUIDialogWnd::OnKeyboardAction(int dik, EUIMessages keyboard_action)
{
    if (!IR_process())
        return false;
    if (inherited::OnKeyboardAction(dik, keyboard_action))
        return true;
    return false;
}

bool CUIDialogWnd::OnControllerAction(int axis, const ControllerAxisState& state, EUIMessages controller_action)
{
    if (!IR_process())
        return false;
    if (inherited::OnControllerAction(axis, state, controller_action))
        return true;
    return false;
}

bool CUIDialogWnd::IR_process()
{
    if (!IsEnabled())
        return false;

    if (GetHolder() && GetHolder()->IgnorePause())
        return true;

    if (Device.Paused() && !WorkInPause())
        return false;

    return true;
}

void CUIDialogWnd::PadHints(xr_vector<SPadHint>& hints) const
{
    hints = m_pad_hints;
    const auto add = [&](EGameActions action, pcstr words)
    {
        if (std::none_of(hints.begin(), hints.end(), [&](const SPadHint& hint) { return hint.action == action; }))
            hints.push_back({ action, words });
    };
    add(kUI_ACCEPT, "st_pad_select");
    add(kUI_BACK, "st_pad_back");
}

void CUIDialogWnd::SetPadHint(EGameActions action, pcstr words)
{
    std::erase_if(m_pad_hints, [&](const SPadHint& hint) { return hint.action == action; });
    if (words && words[0])
        m_pad_hints.push_back({ action, words });
}

void CUIDialogWnd::FillDebugInfo()
{
    CUIWindow::FillDebugInfo();

    if (ImGui::CollapsingHeader(CUIDialogWnd::GetDebugType()))
    {
        ImGui::LabelText("Current holder", "%s", m_pParentHolder ? m_pParentHolder->GetDebugType() : "none");
        ImGui::LabelText("Work in pause", m_bWorkInPause ? "true" : "false");
    }
}

CDialogHolder* CurrentDialogHolder();

void CUIDialogWnd::ShowOrHideDialog(bool bDoHideIndicators)
{
    if (IsShown())
        GetHolder()->StopDialog(this);
    else
        CurrentDialogHolder()->StartDialog(this, bDoHideIndicators);
}

void CUIDialogWnd::ShowDialog(bool bDoHideIndicators)
{
    if (!IsShown())
        CurrentDialogHolder()->StartDialog(this, bDoHideIndicators);
}

void CUIDialogWnd::HideDialog()
{
    if (GetHolder() && IsShown())
        GetHolder()->StopDialog(this);
}
