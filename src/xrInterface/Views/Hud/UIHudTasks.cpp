// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Hud/UIHudTasks.h"

#include "xrInterface/Views/Hud/UIHudLook.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
constexpr float tasks_lowest = UI_BASE_HEIGHT * 0.5f;
constexpr float tasks_apart = 18.f;

struct STaskSign
{
    SUIShapeStyle::Kind kind;
    pcstr color, words;
};
constexpr STaskSign task_signs[] = {
    {SUIShapeStyle::Kind::Box, "text_muted", "text_dim"}, // Ahead
    {SUIShapeStyle::Kind::Box, "text", "text"},           // Now
    {SUIShapeStyle::Kind::Check, "good", "text_dim"},     // Done
    {SUIShapeStyle::Kind::Cross, "bad", "text_dim"},      // Failed
};
static_assert(std::size(task_signs) == size_t(ui::HudStepState::Failed) + 1);

// `rows` of the steps with the one to be done now among them.
size_t first_step(const xr_vector<ui::HudStep>& steps, size_t rows)
{
    const auto now = std::ranges::find(steps, ui::HudStepState::Now, &ui::HudStep::state);
    const size_t at = now != steps.end() ? size_t(now - steps.begin()) : 0;
    return std::min(at > rows / 2 ? at - rows / 2 : 0, steps.size() - rows);
}
} // namespace

CUIHudTasks::CUIHudTasks(CUIXml& maingame) : CUIWindow("CUIHudTasks")
{
    // One block at the top: it grows as a whole.
    SetWndRect(Frect{{0.f, 0.f}, {UI_BASE_WIDTH, tasks_lowest}});
    SetAutoDelete(true);
    StayAwake(true);

    const bool steps = maingame.NavigateToNode("tasks_main:step", 0) && maingame.NavigateToNode("tasks_side:step", 0);
    m_xml = std::make_unique<CUIXml>();
    m_xml->Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, steps ? "maingame.xml" : "ui_custom_msgs.xml");
    if (!steps)
    {
        m_story.node = "main_task";
        m_side.node = "secondary_task";
    }
    Load(m_story);
    Load(m_side);
    ShowChildren(false);

    m_binder.Watch(ui::hud().tasks, [this] { ShowTasks(); });
    m_binder.Bind(ui::hud().tasks_shown, [this](bool) { ShowTasks(); });
}

void CUIHudTasks::Load(SPlace& place)
{
    CUIXml& xml = *m_xml;
    place.title = UIHelper::CreateStatic(xml, place.node, this);
    place.from = place.title->GetWndPos().y;

    string64 path;
    strconcat(path, place.node, ":sign");
    place.sign = UIHelper::CreateStatic(xml, path, this, false);
    strconcat(path, place.node, ":about");
    place.about = UIHelper::CreateStatic(xml, path, this, false);
    strconcat(path, place.node, ":step");
    if (xml.NavigateToNode(path, 0))
    {
        place.first = xml.ReadAttribFlt(path, 0, "y");
        place.height = xml.ReadAttribFlt(path, 0, "height");
    }
}

CUIHudTasks::SStep& CUIHudTasks::Step(SPlace& place, size_t i)
{
    while (place.steps.size() <= i)
    {
        string64 path;
        strconcat(path, place.node, ":step");
        SStep step;
        step.words = UIHelper::CreateStatic(*m_xml, path, this);
        xr_strcat(path, ":sign");
        step.sign = UIHelper::CreateStatic(*m_xml, path, step.words);
        place.steps.push_back(step);
    }
    return place.steps[i];
}

void CUIHudTasks::ShowTasks()
{
    ShowChildren(false);
    Shift(-m_shifted);
    m_shade.set_zero();
    Stale();
    if (!ui::hud().tasks_shown)
        return;

    xr_vector<const ui::HudTask*> tasks;
    for (const auto& row : ui::hud().tasks.Rows())
        tasks.push_back(&row.value);
    if (m_story.height <= 0.f || m_side.height <= 0.f)
    {
        ShowPlain(tasks);
        return;
    }
    if (tasks.empty())
    {
        m_story.title->Show(true);
        m_story.title->SetTextST("st_no_active_task");
        m_story.title->SetWndPos({m_story.title->GetWndPos().x, m_story.from});
        Centre();
        return;
    }

    // Each has a half of the rows there is room for, and what the other one leaves.
    const float room = tasks_lowest - m_story.from - (m_story.first + m_side.first + tasks_apart);
    const size_t rows = size_t(std::max(room / std::max(m_story.height, m_side.height), 2.f));
    const auto wants = [&](size_t i) { return i < tasks.size() ? tasks[i]->steps.size() : 0; };
    const auto share = [&](size_t i) { return std::max(rows / 2, rows - std::min(rows, wants(1 - i))); };

    float top = m_story.from;
    for (size_t i = 0; i < tasks.size(); ++i)
        top = ShowTask(tasks[i]->story ? m_story : m_side, *tasks[i], top, share(i), tasks.size() == 1) + tasks_apart;
    Centre();
}

void CUIHudTasks::ShowPlain(const xr_vector<const ui::HudTask*>& tasks)
{
    m_story.title->Show(true);
    if (tasks.empty())
    {
        m_story.title->SetTextST("st_no_active_task");
        return;
    }
    m_story.title->SetText(tasks[0]->title.c_str());
    m_side.title->SetText((tasks.size() > 1 ? tasks[1]->title : tasks[0]->text).c_str());
    m_side.title->Show(true);
    m_side.title->ResetColorAnimation();
}

float CUIHudTasks::ShowTask(SPlace& place, const ui::HudTask& task, float top, size_t rows, bool alone)
{
    place.title->Show(true);
    place.title->SetText(task.title.c_str());
    place.title->SetWndPos({place.title->GetWndPos().x, top});
    if (place.sign)
    {
        place.sign->Show(true);
        place.sign->SetWndPos({place.sign->GetWndPos().x, top + (place.title->GetHeight() - place.sign->GetHeight()) * 0.5f});
    }
    top += place.first;

    if (task.steps.empty())
    {
        if (!alone || !place.about || !task.text.size())
            return top;
        place.about->Show(true);
        place.about->SetText(task.text.c_str());
        place.about->AdjustHeightToText();
        place.about->SetWndPos({place.about->GetWndPos().x, top});
        return top + place.about->GetHeight();
    }

    const size_t all = task.steps.size(), shown = std::min(all, std::max<size_t>(rows, 1));
    const size_t first = first_step(task.steps, shown);
    for (size_t row = 0; row < shown; ++row)
    {
        // A row of dots stands for the steps there is no room for.
        const bool more = shown > 2 && ((row == 0 && first > 0) || (row + 1 == shown && first + shown < all));
        const ui::HudStep& step = task.steps[first + row];
        ShowStep(place, row, more ? "..." : step.title.c_str(), more ? std::nullopt : std::optional(step.state), top);
        top += place.height;
    }
    return top;
}

void CUIHudTasks::ShowStep(SPlace& place, size_t row, pcstr words, std::optional<ui::HudStepState> state, float top)
{
    const STaskSign& look = task_signs[size_t(state.value_or(ui::HudStepState::Ahead))];
    SStep& step = Step(place, row);
    step.words->Show(true);
    step.words->SetText(words);
    step.words->SetTextColor(ui::hud_look::Color(look.words));
    step.words->SetWndPos({step.words->GetWndPos().x, top});
    step.sign->Show(state.has_value());

    auto skin = std::make_unique<SUIShapeSkin>();
    SUIShapeStyle& sign = skin->looks[SUIShapeSkin::Normal];
    sign = ui::hud_look::Sign(look.kind, ui::hud_look::Color(look.color));
    if (look.kind == SUIShapeStyle::Kind::Box)
        sign.border = 0.f;
    step.sign->SetShapeSkin(std::move(skin));
}

void CUIHudTasks::Centre()
{
    float left = UI_BASE_WIDTH, right = 0.f, low = 0.f;
    const auto take = [&](CUIStatic* words)
    {
        if (!words || !words->IsShown())
            return;
        const Frect rect = words->GetWndRect();
        left = std::min(left, rect.lt.x);
        right = std::max(right, rect.lt.x + std::min(ui::hud_look::WidthOf(*words), rect.width()));
        low = std::max(low, rect.rb.y);
    };
    for (SPlace* const place : {&m_story, &m_side})
    {
        if (place->sign && place->sign->IsShown())
            left = std::min(left, place->sign->GetWndPos().x);
        take(place->title);
        take(place->about);
        for (const SStep& step : place->steps)
            take(step.words);
    }
    Shift((UI_BASE_WIDTH - left - right) * 0.5f);
    m_shade.set(left + m_shifted, m_story.from, right + m_shifted, low);
}

void CUIHudTasks::Shift(float by)
{
    for (CUIWindow* const piece : GetChildWndList())
        piece->MoveWndDelta(by, 0.f);
    m_shifted += by;
}

void CUIHudTasks::Update()
{
    m_binder.Show(ui::hud());
    CUIWindow::Update();
}

void CUIHudTasks::Draw()
{
    if (m_shade.width() > 0.f)
        ui::hud_look::Haze(m_shade);
    CUIWindow::Draw();
}
