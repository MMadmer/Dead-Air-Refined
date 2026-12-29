// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Pda/UITaskWnd.h"

#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrInterface/Views/Pda/UIMapFilters.h"
#include "xrInterface/Views/Pda/UIMapLegend.h"
#include "xrInterface/Views/Pda/UIMapWnd.h"
#include "xrInterface/Views/Pda/UISecondTaskWnd.h"
#include "xrUICore/Buttons/UI3tButton.h"
#include "xrUICore/Cursor/UICursor.h"
#include "xrUICore/Static/UIPadGlyph.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/Windows/UIFrameLineWnd.h"
#include "xrUICore/Windows/UIFrameWindow.h"

namespace
{
constexpr pcstr PDA_TASK_XML = "pda_tasks.xml";
}

// ---- the followed task
void CUITaskItem::Init(CUIXml& xml, const pcstr path)
{
    string512 node;
    const auto of = [&](const pcstr name) {
        strconcat(node, path, ":", name);
        return node;
    };
    CUIXmlInit::InitWindow(xml, path, 0, this);
    m_hint_wait = u32(xml.ReadAttribInt(path, 0, "hint_wt", 500));
    m_icon = UIHelper::CreateStatic(xml, of("t_icon"), this, false);
    m_icon_over = UIHelper::CreateStatic(xml, of("t_icon_over"), this, false);
    m_caption = UIHelper::CreateStatic(xml, of("t_caption"), this);
    m_caption->SetEllipsis(true);
    m_caption_width = m_caption->GetWidth();
    m_step = UIHelper::CreateStatic(xml, of("t_step"), this, false);
    if (!m_step)
        return;
    m_step->SetEllipsis(true);
    m_step_gap = xml.ReadAttribFlt(of("t_step"), 0, "gap", 12.f);
    m_sign = pda::make_shape(xml, of("t_sign"), this);
}

void CUITaskItem::ShowTask(const ui::TaskView* const task)
{
    if (const shared_str now = task ? task->id : shared_str(); std::exchange(m_task, now) != now)
        ForgetHint();
    Show(task != nullptr);
    if (!task)
        return;
    if (m_icon)
        m_icon->InitTexture(task->icon.c_str(), false);
    if (m_icon_over)
        m_icon_over->SetVisible(m_icon && task->icon.size());
    m_caption->SetWidth(m_caption_width);
    m_caption->SetText(task->name.c_str());
    if (!m_step)
        return;

    const auto step = std::ranges::find(task->steps, ui::StepState::Current, &ui::StepView::state);
    const bool has = step != task->steps.end();
    m_step->SetVisible(has);
    if (m_sign)
        m_sign->SetVisible(has);
    if (!has)
        return;
    // The step stands after the name, whatever its length.
    m_caption->AdjustWidthToText();
    m_caption->SetWidth(std::min(m_caption->GetWidth(), m_caption_width * 0.6f));
    float x = m_caption->GetWndPos().x + m_caption->GetWidth() + m_step_gap;
    if (m_sign)
    {
        m_sign->SetWndPos({x, m_sign->GetWndPos().y});
        x += m_sign->GetWidth() + m_step_gap;
    }
    m_step->Place({x, m_step->GetWndPos().y},
        {m_caption->GetWndPos().x + m_caption_width - x, m_step->GetHeight()});
    m_step->SetText(step->words.c_str());
}

void CUITaskItem::OnFocusReceive()
{
    inherited::OnFocusReceive();
    m_over = Device.dwTimeContinual;
}

void CUITaskItem::OnFocusLost()
{
    inherited::OnFocusLost();
    ForgetHint();
}

void CUITaskItem::ForgetHint()
{
    m_over = Device.dwTimeContinual;
    if (std::exchange(m_hinted, false) && hint)
        hint(false);
}

void CUITaskItem::Update()
{
    inherited::Update();
    if (m_hinted || !CursorOverWindow() || Device.dwTimeContinual - m_over < m_hint_wait || !hint)
        return;
    m_hinted = true;
    hint(true);
}

// ---- the page
CUITaskWnd::CUITaskWnd(UIHint* const hint) : CUIPdaPage("CUITaskWnd"), hint_wnd(hint) {}

CUITaskWnd::~CUITaskWnd()
{
    // The map tells the page what happens in it until the end.
    xr_delete(m_map);
}

bool CUITaskWnd::Init()
{
    if (!m_xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, PDA_TASK_XML, false))
        return false;
    CUIXmlInit::InitWindow(m_xml, "main_wnd", 0, this);

    if (!UIHelper::CreateFrameWindow(m_xml, "background", this, false))
        std::ignore = UIHelper::CreateFrameLine(m_xml, "background", this, false);
    std::ignore = UIHelper::CreateFrameLine(m_xml, "task_split", this, false);

    m_filters = xr_new<CUIMapFilters>();
    if (m_filters->Init(m_xml))
    {
        m_filters->SetAutoDelete(true);
        AttachChild(m_filters);
        m_filters->SetMessageTarget(this);
    }
    else
        xr_delete(m_filters);

    m_map = xr_new<CUIMapWnd>();
    m_map->SetAutoDelete(false);
    m_map->Init(PDA_TASK_XML, "map_wnd");
    AttachChild(m_map);

    std::ignore = UIHelper::CreateStatic(m_xml, "center_background", this, false);
    std::ignore = UIHelper::CreateStatic(m_xml, "line_devider", this, false);

    InitItem(m_story, "storyline_task_item");
    m_story_pushes = m_xml.ReadAttribInt("storyline_task_item", 0, "pushes", 0) == 1;
    if (m_xml.NavigateToNode("secondary_task_item"))
    {
        InitItem(m_side, "secondary_task_item");
        ui::tasks().follow_two();
    }

    const auto button = [this](const pcstr node, const CUIWndCallback::void_function& click) {
        CUI3tButton* const made = UIHelper::Create3tButton(m_xml, node, this, false);
        if (made)
        {
            Register(made);
            AddCallback(made, BUTTON_CLICKED, click);
        }
        return made;
    };
    m_btn_focus = button("btn_task_focus", MakeDelegate<&CUITaskWnd::OnStory>(this));
    m_btn_focus2 = button("btn_task_focus2", MakeDelegate<&CUITaskWnd::OnSide>(this));
    if (CUI3tButton* const list = button("btn_second_task", MakeDelegate<&CUITaskWnd::OnList>(this)))
        list->SetAccelerator(kSCORES, false, 2);
    m_index = UIHelper::CreateStatic(m_xml, "second_task_index", this, false);

    m_list = xr_new<UITaskListWnd>();
    m_list->SetAutoDelete(true);
    m_list->init_from_xml(m_xml, "second_task_wnd");
    m_list->ShowOnlySecondaryTasks(m_side != nullptr);
    m_list->SetMessageTarget(this);
    m_list->choose = [this](const shared_str& task, const u16 step) {
        // A step is shown at once; a task by a second click, which a gamepad has not.
        const ui::TaskView* const chosen = ui::tasks().tasks.Find(task);
        const bool shown = step || (UIPadGlyph::InUse() && chosen && chosen->followed);
        ui::tasks().follow(task, step);
        ui::tasks().Expire();
        if (shown)
            GoTo(task, step);
    };
    m_list->to_map = [this](const shared_str& task, const u16 step) { GoTo(task, step); };
    m_list->mark = [this](const shared_str& task, const u16 step, const bool shown) {
        if (IsSecondaryTasksEnabled())
            ui::tasks().mark(task, step, shown);
        ui::tasks().Expire();
    };
    m_list->hint = [this](const shared_str& task, const u16 step, CUIWindow* const owner) {
        TellOf(task, step, owner);
    };
    m_map->AttachChild(m_list);
    m_list->SetVisible(false);
    m_list->Enable(false); // the sheet's own Show takes the keyboard

    m_legend = xr_new<UIMapLegend>();
    m_legend->SetAutoDelete(true);
    m_legend->init_from_xml(m_xml, "map_legend_wnd");
    m_map->AttachChild(m_legend);
    m_legend->SetMessageTarget(this);
    m_legend->Show(false);

    m_binder.Watch(ui::tasks().tasks, [this] { ShowTasks(); });
    return true;
}

void CUITaskWnd::InitItem(CUITaskItem*& item, const pcstr node)
{
    item = xr_new<CUITaskItem>();
    item->SetAutoDelete(true);
    AttachChild(item);
    item->Init(m_xml, node);
    CUITaskItem* const made = item;
    made->act = [this, made] {
        if (UIPadGlyph::InUse())
            GoTo(made->Task(), 0);
    };
    made->act_twice = [this, made] { GoTo(made->Task(), 0); };
    made->hint = [this, made](const bool shown) { TellOf(made->Task(), 0, shown ? made : nullptr); };
}

xr_vector<SInputRow> CUITaskWnd::Inputs()
{
    const auto no_filters = [this] { return !m_filters || !m_filters->IsActivated(); };
    const auto on_map = [this, no_filters] { return !m_list->IsShown() && no_filters(); };
    return {
        {.action = kUI_ACTION_1, .words = "missions_list", .act = [this](int) { OnList(nullptr, nullptr); },
            .can = no_filters},
        {.action = kUI_ACTION_2,
            .words = "pda_legend_caption",
            .act = [this](int) { Switch_ShowMapLegend(); },
            .can = on_map},
        {.action = kUI_CLICK_2,
            .with = kUI_CLICK_1,
            .words = "st_pda_zoom",
            .act = [this](const int way) { way < 0 ? m_map->ViewZoomOut() : m_map->ViewZoomIn(); },
            .can = on_map},
    };
}

void CUITaskWnd::ReloadTaskInfo()
{
    ui::tasks().show_marks(
        {IsTreasuresEnabled(), IsPrimaryObjectsEnabled(), IsSecondaryTasksEnabled(), IsQuestNpcsEnabled()});
    ui::tasks().Expire();
}

void CUITaskWnd::ShowTasks()
{
    const auto& tasks = ui::tasks().tasks;
    // A new task brings marks of its own, and so does its next step.
    xr_vector<std::pair<shared_str, u16>> steps;
    for (const auto& row : tasks.Rows())
    {
        const auto now = std::ranges::find(row.value.steps, ui::StepState::Current, &ui::StepView::state);
        steps.emplace_back(row.value.id, now != row.value.steps.end() ? now->id : u16(0));
    }
    if (std::exchange(m_steps, steps) != steps)
        ReloadTaskInfo();

    const ui::TaskView* story = nullptr;
    const ui::TaskView* side = nullptr;
    for (const auto& row : tasks.Rows())
        if (row.value.followed)
            (m_side && !row.value.story ? side : story) = &row.value;

    m_story->ShowTask(story);
    GiveRow(story != nullptr);
    if (m_side)
        m_side->ShowTask(side);
    if (m_btn_focus)
        m_btn_focus->Show(story && story->leads);
    if (m_btn_focus2)
        m_btn_focus2->Show(side && side->leads);
    ShowIndex(side ? side : story);
}

// The followed task moves the rest of the page down, and the map is lower by its row.
void CUITaskWnd::GiveRow(const bool given)
{
    if (!m_story_pushes || std::exchange(m_story_row, given) == given)
        return;
    const float by = given ? m_story->GetHeight() : -m_story->GetHeight();
    for (CUIWindow* const child : GetChildWndList())
    {
        if (child != m_story && child != m_btn_focus && child != m_map)
            child->SetWndPos({child->GetWndPos().x, child->GetWndPos().y + by});
    }
    m_map->MoveTop(by);
}

void CUITaskWnd::ShowIndex(const ui::TaskView* const followed)
{
    if (!m_index)
        return;
    m_index->SetVisible(followed != nullptr);
    if (!followed)
        return;
    int index = 0, count = 0;
    for (const auto& row : ui::tasks().tasks.Rows())
        if (row.value.story == followed->story)
        {
            ++count;
            if (&row.value == followed)
                index = count;
        }
    string32 words;
    xr_sprintf(words, "%d / %d", index, count);
    m_index->SetText(words);
}

void CUITaskWnd::GoTo(const shared_str& id, const u16 step)
{
    const ui::TaskView* const task = ui::tasks().tasks.Find(id);
    if (!task || (!task->story && !IsSecondaryTasksEnabled()))
        return;
    if (const std::optional<ui::MapPlace> place = ui::tasks().find(id, step))
        m_map->SetTargetMap(place->level, place->at, true);
    ui::tasks().Expire();
}

void CUITaskWnd::TellOf(const shared_str& task, const u16 step, CUIWindow* const owner)
{
    if (!owner)
    {
        m_map->HideCurHint();
        return;
    }
    if (const std::optional<ui::MapCard> card = ui::tasks().card(task, step))
        m_map->ShowHintTask(*card, owner);
}

void CUITaskWnd::OnList(CUIWindow*, void*)
{
    Show_TaskListWnd(!m_list->IsShown());
}

void CUITaskWnd::Show_TaskListWnd(const bool status) const
{
    m_map->HideCurHint();
    m_list->Show(status);
}

void CUITaskWnd::Switch_ShowMapLegend() const
{
    m_legend->Show(!m_legend->IsShown());
}

void CUITaskWnd::DrawHint() { m_map->DrawHint(); }

bool CUITaskWnd::PointsFreely() const { return !m_list->IsShown(); }

void CUITaskWnd::Show(const bool status)
{
    inherited::Show(status);
    m_map->Show(status);
    m_map->HideCurHint();
    m_legend->Show(false);
    // The list stays as the player left it, only its keys go with the page.
    m_list->TakeKeys(status && m_list->IsShown());
    if (status)
        ReloadTaskInfo();
}

void CUITaskWnd::Update()
{
    m_binder.Show(ui::tasks());
    inherited::Update();
}

bool CUITaskWnd::OnKeyboardAction(const int dik, const EUIMessages keyboard_action)
{
    // With a keyboard the way back closes the PDA at once.
    if (m_legend->IsShown() && UIPadGlyph::InUse() && IsBinded(kUI_BACK, dik, EKeyContext::UI))
    {
        if (keyboard_action == WINDOW_KEY_PRESSED)
            m_legend->Show(false);
        return true;
    }
    if (m_pKeyboardCapturer && UIPadGlyph::InUse())
        return m_pKeyboardCapturer->OnKeyboardAction(dik, keyboard_action);
    return inherited::OnKeyboardAction(dik, keyboard_action);
}

bool CUITaskWnd::OnControllerAction(
    const int axis, const ControllerAxisState& state, const EUIMessages controller_action)
{
    if (m_pKeyboardCapturer && UIPadGlyph::InUse())
        return m_pKeyboardCapturer->OnControllerAction(axis, state, controller_action);
    return inherited::OnControllerAction(axis, state, controller_action);
}

void CUITaskWnd::SendMessage(CUIWindow* pWnd, const s16 msg, void* pData)
{
    if (msg == PDA_TASK_RELOAD_FILTERS)
    {
        ReloadTaskInfo();
        return;
    }
    if (msg == WINDOW_KEYBOARD_CAPTURE_LOST && pWnd == this && (pData == m_filters || pData == m_list))
    {
        if (UIPadGlyph::InUse())
            GetUICursor().WarpToWindow(m_map, true);
        return;
    }
    inherited::SendMessage(pWnd, msg, pData);
    CUIWndCallback::OnEvent(pWnd, msg, pData);
}

bool CUITaskWnd::IsTreasuresEnabled() const
{
    return !m_filters || m_filters->IsFilterEnabled(CUIMapFilters::Treasures);
}

bool CUITaskWnd::IsQuestNpcsEnabled() const
{
    return !m_filters || m_filters->IsFilterEnabled(CUIMapFilters::QuestNpcs);
}

bool CUITaskWnd::IsSecondaryTasksEnabled() const
{
    return !m_filters || m_filters->IsFilterEnabled(CUIMapFilters::SecondaryTasks);
}

bool CUITaskWnd::IsPrimaryObjectsEnabled() const
{
    return !m_filters || m_filters->IsFilterEnabled(CUIMapFilters::PrimaryObjects);
}

void CUITaskWnd::TreasuresEnabled(const bool enable)
{
    if (m_filters)
        m_filters->SetFilterEnabled(CUIMapFilters::Treasures, enable);
}

void CUITaskWnd::QuestNpcsEnabled(const bool enable)
{
    if (m_filters)
        m_filters->SetFilterEnabled(CUIMapFilters::QuestNpcs, enable);
}

void CUITaskWnd::SecondaryTasksEnabled(const bool enable)
{
    if (m_filters)
        m_filters->SetFilterEnabled(CUIMapFilters::SecondaryTasks, enable);
}

void CUITaskWnd::PrimaryObjectsEnabled(const bool enable)
{
    if (m_filters)
        m_filters->SetFilterEnabled(CUIMapFilters::PrimaryObjects, enable);
}
