// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Pda/UISecondTaskWnd.h"

#include "xrCore/Tuning.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrInterface/Views/Pda/UIPdaPage.h"
#include "xrUICore/Buttons/UI3tButton.h"
#include "xrUICore/Buttons/UICheckButton.h"
#include "xrUICore/Cursor/UICursor.h"
#include "xrUICore/Static/UIPadGlyph.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/ui_focus.h"
#include "xrUICore/Windows/UIFrameWindow.h"

namespace
{
struct PdaTasksData
{
    shared_str story_sign, side_sign;
    shared_str done_colour, failed_colour, current_colour, ahead_colour;
    shared_str words_colour, words_colour_current;
    float step_height, step_indent, step_sign, step_sign_gap;
    u32 hidden_alpha, hint_wait;
    void Read(const Tuning::Section& in)
    {
        in(story_sign, "story_sign");
        in(side_sign, "side_sign");
        in(done_colour, "done_colour");
        in(failed_colour, "failed_colour");
        in(current_colour, "current_colour");
        in(ahead_colour, "ahead_colour");
        in(words_colour, "words_colour");
        in(words_colour_current, "words_colour_current");
        in(step_height, "step_height");
        in(step_indent, "step_indent");
        in(step_sign, "step_sign");
        in(step_sign_gap, "step_sign_gap");
        in(hidden_alpha, "hidden_alpha", 0, 255);
        in(hint_wait, "hint_wait");
    }
};
const Tuning::Table<PdaTasksData> g_pda_tasks{"engine_pda_tasks"};

pcstr task_mark(const ui::TaskView& task)
{
    return (task.story ? g_pda_tasks->story_sign : g_pda_tasks->side_sign).c_str();
}
} // namespace

// ---- a line
void UITaskListWndItem::Init(CUIXml& xml, const pcstr path)
{
    string512 task, step, node;
    strconcat(task, path, ":task_item");
    strconcat(step, path, ":step_item");
    const auto of = [&](const pcstr item, const pcstr name) {
        strconcat(node, item, ":", name);
        return node;
    };

    CUIXmlInit::InitWindow(xml, task, 0, this);
    m_task_height = GetHeight();
    m_story = UIHelper::CreateStatic(xml, of(task, "st_story"), this, false);
    m_name = UIHelper::CreateStatic(xml, of(task, "name"), this);
    m_name->SetEllipsis(true);
    m_new = pda::make_shape(xml, of(task, "new"), this);
    m_btn_focus = UIHelper::Create3tButton(xml, of(task, "btn_focus"), this, false);
    if (m_btn_focus)
    {
        m_btn_focus->SetMessageTarget(this);
        UI().Focus().UnregisterFocusable(m_btn_focus);
    }
    m_btn_view = UIHelper::CreateCheck(xml, of(task, "btn_view"), this, false);
    if (m_btn_view)
    {
        m_btn_view->SetMessageTarget(this);
        UI().Focus().UnregisterFocusable(m_btn_view);
    }
    m_color_active = CUIXmlInit::GetColor(xml, of(task, "activ"), 0, u32(-1));
    m_color_unread = CUIXmlInit::GetColor(xml, of(task, "unread"), 0, u32(-1));
    m_color_read = CUIXmlInit::GetColor(xml, of(task, "read"), 0, u32(-1));

    if (xml.NavigateToNode(step))
    {
        m_step_height = xml.ReadAttribFlt(step, 0, "height", g_pda_tasks->step_height);
        m_sign = UIHelper::CreateShape(xml, of(step, "sign"), this);
        m_words = UIHelper::CreateStatic(xml, of(step, "words"), this);
        m_words_now = UIHelper::CreateStatic(xml, of(step, "words_now"), this, false);
        m_place = UIHelper::CreateStatic(xml, of(step, "place"), this, false);
    }
    else
    {
        // A layout older than the steps says nothing of them.
        const float indent = g_pda_tasks->step_indent, side = g_pda_tasks->step_sign;
        m_step_height = g_pda_tasks->step_height;
        m_sign = xr_new<CUIShape>();
        m_sign->SetAutoDelete(true);
        AttachChild(m_sign);
        m_sign->Place({indent - side - g_pda_tasks->step_sign_gap, (m_step_height - side) * 0.5f}, {side, side});
        m_words = xr_new<CUIStatic>("Step");
        m_words->SetAutoDelete(true);
        AttachChild(m_words);
        m_words->Place({indent, 0.f}, {GetWidth() - indent, m_step_height});
        m_words->SetFont(m_name->GetFont());
    }
    m_words->SetEllipsis(true);
}

void UITaskListWndItem::Show(const ui::TaskView& task, const ui::StepView* const step)
{
    const bool is_task = !step;
    // The card of what stood here before goes, that of the new one comes in its time.
    if (const std::pair now(task.id, step ? step->id : u16(-1)); std::exchange(m_of, now) != now)
        ForgetHint();
    const auto show = [](CUIWindow* const part, const bool shown) {
        if (part)
            part->Show(shown);
    };
    show(m_story, is_task);
    show(m_name, is_task);
    show(m_new, is_task && !task.read && !task.followed);
    show(m_btn_focus, is_task && task.leads);
    show(m_btn_view, is_task && task.placed);
    show(m_sign, !is_task);
    const bool now = step && step->state == ui::StepState::Current && m_words_now;
    show(m_words, !is_task && !now);
    show(m_words_now, now);
    show(m_place, step && step->placed);

    SetHeight(is_task ? m_task_height : m_step_height);
    is_task ? ShowTask(task) : ShowStep(task, *step);
}

void UITaskListWndItem::ShowTask(const ui::TaskView& task)
{
    chosen = task.followed;
    if (m_story)
        m_story->InitTexture(task_mark(task), false);
    m_name->SetText(task.name.c_str());
    m_name->SetTextColor(task.followed ? m_color_active : task.read ? m_color_read : m_color_unread);
    if (m_btn_view)
        m_btn_view->SetCheck(!task.marked);
}

void UITaskListWndItem::ShowStep(const ui::TaskView& task, const ui::StepView& step)
{
    using Kind = SUIShapeStyle::Kind;
    chosen = false;
    const bool now = step.state == ui::StepState::Current;
    const auto sign = [this](const Kind kind, const shared_str& colour) {
        pda::set_sign(m_sign, kind, pda::color(colour.c_str()));
    };
    switch (step.state)
    {
    case ui::StepState::Done: sign(Kind::Check, g_pda_tasks->done_colour); break;
    case ui::StepState::Failed: sign(Kind::Cross, g_pda_tasks->failed_colour); break;
    case ui::StepState::Current: sign(Kind::Box, g_pda_tasks->current_colour); break;
    case ui::StepState::Ahead: sign(Kind::Box, g_pda_tasks->ahead_colour); break;
    }
    CUIStatic* const words = now && m_words_now ? m_words_now : m_words;
    words->SetText(step.words.c_str());
    if (words == m_words)
        words->SetTextColor(
            pda::color((now ? g_pda_tasks->words_colour_current : g_pda_tasks->words_colour).c_str()));
    if (!m_place || !step.placed)
        return;
    m_place->InitTexture(task_mark(task), false);
    m_place->SetTextureColor(color_rgba(255, 255, 255, step.marked ? 255u : g_pda_tasks->hidden_alpha));
}

void UITaskListWndItem::SendMessage(CUIWindow* pWnd, s16 msg, void* pData)
{
    if (msg == BUTTON_CLICKED && pWnd == m_btn_focus && to_map)
        to_map();
    else if (msg == BUTTON_CLICKED && pWnd == m_btn_view && mark)
        mark(!m_btn_view->GetCheck());
    else
        inherited::SendMessage(pWnd, msg, pData);
}

void UITaskListWndItem::OnFocusReceive()
{
    inherited::OnFocusReceive();
    m_over = Device.dwTimeContinual;
}

void UITaskListWndItem::OnFocusLost()
{
    inherited::OnFocusLost();
    ForgetHint();
}

void UITaskListWndItem::ForgetHint()
{
    m_over = Device.dwTimeContinual;
    if (std::exchange(m_hinted, false) && hint)
        hint(false);
}

void UITaskListWndItem::Update()
{
    inherited::Update();
    if (m_hinted || !CursorOverWindow() || Device.dwTimeContinual - m_over < g_pda_tasks->hint_wait || !hint)
        return;
    m_hinted = true;
    hint(true);
}

// ---- the sheet
void UITaskListWnd::init_from_xml(CUIXml& xml, const pcstr path)
{
    m_xml = &xml;
    CUIXmlInit::InitWindow(xml, path, 0, this);
    string512 node;
    const auto of = [&](const pcstr name) {
        strconcat(node, path, ":", name);
        return node;
    };
    std::ignore = UIHelper::CreateFrameWindow(xml, of("background_frame"), this, false);
    std::ignore = UIHelper::CreateStatic(xml, of("t_caption"), this, false);
    m_counter = UIHelper::CreateStatic(xml, of("t_counter"), this, false);
    if (CUI3tButton* const close = UIHelper::Create3tButton(xml, of("btn_close"), this, false))
    {
        close->SetAccelerator(kUI_BACK, false, 2);
        Register(close);
        AddCallback(close, BUTTON_CLICKED, MakeDelegate<&UITaskListWnd::OnClose>(this));
        UI().Focus().UnregisterFocusable(close);
    }

    m_rows = xr_new<CUIRows>();
    m_rows->SetAutoDelete(true);
    AttachChild(m_rows);
    m_rows->InitRows(xml, of("task_list"));
    m_rows->SetRows(
        [this, sheet = shared_str(path)]() -> CUIWindow* {
            auto* const row = xr_new<UITaskListWndItem>();
            row->Init(*m_xml, sheet.c_str());
            return row;
        },
        [this](CUIWindow& row, const int number) { FillRow(static_cast<UITaskListWndItem&>(row), number); });

    m_binder.Watch(ui::tasks().tasks, [this] { ShowTasks(); });
}

void UITaskListWnd::ShowTasks()
{
    m_lines.clear();
    size_t shown = 0;
    const auto& tasks = ui::tasks().tasks;
    for (size_t i = 0; i < tasks.Size(); ++i)
    {
        const ui::TaskView& task = tasks[i];
        if (m_only_side && task.story)
            continue;
        ++shown;
        m_lines.push_back({i, -1});
        for (size_t step = 0; step < task.steps.size(); ++step)
            m_lines.push_back({i, int(step)});
    }
    pda::write(m_counter, int(shown));
    m_rows->Fill(int(m_lines.size()));
}

void UITaskListWnd::FillRow(UITaskListWndItem& row, const int number)
{
    // The model may have gone ahead of the lines; the next update lists them anew.
    const Line& line = m_lines[number];
    const auto& tasks = ui::tasks().tasks;
    if (line.task >= tasks.Size() || line.step >= int(tasks[line.task].steps.size()))
        return;
    const ui::TaskView& task = tasks[line.task];
    const ui::StepView* const now = line.step >= 0 ? &task.steps[line.step] : nullptr;
    const shared_str id = task.id;
    const u16 step = now ? now->id : u16(0);
    row.Show(task, now);
    row.act = [this, id, step] { choose(id, step); };
    row.act_twice = [this, id, step] { to_map(id, step); };
    row.to_map = row.act_twice;
    row.mark = [this, id, step](const bool shown) { mark(id, step, shown); };
    row.hint = [this, id, step, &row](const bool shown) { hint(id, step, shown ? &row : nullptr); };
}

void UITaskListWnd::Show(const bool status)
{
    if (status == IsShown())
        return;
    inherited::Show(status);
    if (status)
    {
        m_binder.Forget();
        m_binder.Show(ui::tasks());
    }
    TakeKeys(status);
}

void UITaskListWnd::TakeKeys(const bool take)
{
    auto& focus = UI().Focus();
    CUIWindow* const page = GetMessageTarget();
    if (!take)
    {
        if (page->GetKeyboardCapturer() == this)
            page->SetKeyboardCapture(this, false);
        if (focus.GetLocker() != this)
            return;
        focus.Unlock();
        if (page->IsShown())
            page->SendMessage(page, WINDOW_KEYBOARD_CAPTURE_LOST, this);
        return;
    }
    page->SetKeyboardCapture(this, true);
    focus.LockToWindow(this);
    if (!UIPadGlyph::InUse())
        return;
    if (const CUIWindow* const first = m_rows->Row(0))
        focus.SetFocused(first);
    else
        GetUICursor().WarpToWindow(m_rows, true);
}

void UITaskListWnd::Update()
{
    inherited::Update();
    m_binder.Show(ui::tasks());
}

bool UITaskListWnd::OnMouseAction(const float x, const float y, const EUIMessages mouse_action)
{
    // The map under it takes nothing of what happens over the sheet.
    inherited::OnMouseAction(x, y, mouse_action);
    return true;
}

bool UITaskListWnd::ScrollAt(const Fvector2& at, const float by)
{
    inherited::ScrollAt(at, by);
    return true;
}

void UITaskListWnd::SendMessage(CUIWindow* pWnd, s16 msg, void* pData)
{
    CUIWndCallback::OnEvent(pWnd, msg, pData);
}
