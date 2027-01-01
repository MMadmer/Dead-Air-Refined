#include "pch.hpp"

#include "xrInterface/Views/Pda/UIMapFilters.h"
#include "xrEngine/xr_level_controller.h"
#include "xrInterface/Stage/PadStage.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrUICore/Buttons/UICheckButton.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/ui_base.h"
#include "xrUICore/ui_focus.h"
#include "xrUICore/XML/UIXmlInitBase.h"
#include "xrUICore/XML/xrUIXmlParser.h"

CUIMapFilters::CUIMapFilters() : CUIWindow("Map locations filters") {}

bool CUIMapFilters::Init(CUIXml& xml)
{
    bool result = false;

    const bool convertPosToOurs = !CUIXmlInit::InitWindow(xml, "filters_wnd", 0, this, false);

    constexpr std::tuple<eSpotsFilter, pcstr> filters[] =
    {
        { Treasures,      "filter_treasures" },
        { QuestNpcs,      "filter_quest_npcs" },
        { SecondaryTasks, "filter_secondary_tasks" },
        { PrimaryObjects, "filter_primary_objects" },
    };

    for (const auto& [filter_id, filter_section] : filters)
    {
        auto& filter = m_filters[filter_id];
        filter = UIHelper::CreateCheck(xml, filter_section, this, false);
        if (!filter)
            continue;

        filter->SetMessageTarget(this);
        filter->SetWindowName(filter_section);
        filter->SetCheck(true);

        result = true;
    }

    if (result && convertPosToOurs)
    {
        // Adjust this window rect first
        Frect rect{{type_max<float>, type_max<float>}, {0, 0}};

        for (const auto filter : m_filters)
        {
            if (!filter)
                continue;
            rect.lt.min(filter->GetWndPos());
            Frect filterRect;
            filter->GetWndRect(filterRect);
            rect.rb.max(filterRect.rb);
        }

        SetWndRect(rect);

        // Adjust filters positions
        for (const auto filter : m_filters)
        {
            if (!filter)
                continue;
            Fvector2 ourAbsPos;
            GetAbsolutePos(ourAbsPos);
            const Fvector2& pos = filter->GetWndPos();
            filter->SetWndPos({ pos.x - ourAbsPos.x, pos.y - ourAbsPos.y });
        }
    }

    return result;
}

void CUIMapFilters::Reset()
{
    inherited::Reset();
    Activate(false);
}

bool CUIMapFilters::Activate(bool activate)
{
    m_activated = activate;

    auto& focus = UI().Focus();
    if (activate)
    {
        GetMessageTarget()->SetKeyboardCapture(this, true);
        focus.LockToWindow(this);
        focus.SetFocused(m_filters[0]);
    }
    else
    {
        if (GetMessageTarget()->GetKeyboardCapturer() == this)
            GetMessageTarget()->SetKeyboardCapture(nullptr, true);
        if (focus.GetLocker() == this)
            focus.Unlock();
        GetMessageTarget()->SendMessage(GetMessageTarget(), WINDOW_KEYBOARD_CAPTURE_LOST, this);
    }
    return true;
}

bool CUIMapFilters::OnKeyboardAction(int dik, EUIMessages keyboard_action)
{
    if (!m_activated)
    {
        // A button the strip gives another meaning is not the filters'.
        const bool taken = CPadStage::IsButton(dik) && GetBindedAction(dik, EKeyContext::UI) != kNOTBINDED;
        if (!taken && IsBinded(kPDA_FILTER_TOGGLE, dik, EKeyContext::PDA))
        {
            Activate(true);
            return true;
        }
        return false;
    }

    if (inherited::OnKeyboardAction(dik, keyboard_action))
        return true;

    auto action = GetBindedAction(dik, EKeyContext::UI);
    if (action == kNOTBINDED)
        action = GetBindedAction(dik);

    switch (action)
    {
    case kQUIT:
    case kUI_BACK:
        Activate(false);
        return true;

    case kENTER:
    case kUI_ACCEPT:
        if (keyboard_action == WINDOW_KEY_PRESSED)
        {
            if (const auto filter = GetSelectedFilter())
                filter->OnMouseDown(MOUSE_1);
        }
        return true;

    case kUI_ACTION_1:
    case kUI_ACTION_2:
        return true; // intercept
    default: break;
    }

    return false;
}

void CUIMapFilters::SendMessage(CUIWindow* pWnd, s16 msg, void* pData)
{
    if (msg == BUTTON_CLICKED)
    {
        // This cycle could be implemented through CUIWndCallback,
        // but we don't need it too much here
        for (const auto filter : m_filters)
        {
            if (filter == pWnd)
            {
                GetMessageTarget()->SendMessage(this, PDA_TASK_RELOAD_FILTERS, nullptr);
                return;
            }
        }
    }
    else if (msg == WINDOW_KEYBOARD_CAPTURE_LOST && pWnd == GetMessageTarget())
    {
        if (m_activated)
            Activate(false);
        return;
    }
    else if (msg == WINDOW_FOCUS_LOST && pWnd == this)
    {
        if (m_activated)
            Activate(false);
        return;
    }
    inherited::SendMessage(pWnd, msg, pData);
}

CUICheckButton* CUIMapFilters::GetSelectedFilter() const
{
    auto focused = UI().Focus().GetFocused();
    if (IsChild(focused))
        return static_cast<CUICheckButton*>(focused);
    return nullptr;
}

void CUIMapFilters::Tick(const ui::MarksShown& shown)
{
    const auto tick = [this](const eSpotsFilter filter, const bool is_shown) {
        if (m_filters[filter])
            m_filters[filter]->SetCheck(is_shown);
    };
    tick(Treasures, shown.treasures);
    tick(QuestNpcs, shown.quest_people);
    tick(SecondaryTasks, shown.secondary_tasks);
    tick(PrimaryObjects, shown.primary_objects);
}

ui::MarksShown CUIMapFilters::Chosen(ui::MarksShown shown) const
{
    const auto read = [this](const eSpotsFilter filter, bool& is_shown) {
        if (m_filters[filter])
            is_shown = m_filters[filter]->GetCheck();
    };
    read(Treasures, shown.treasures);
    read(QuestNpcs, shown.quest_people);
    read(SecondaryTasks, shown.secondary_tasks);
    read(PrimaryObjects, shown.primary_objects);
    return shown;
}
