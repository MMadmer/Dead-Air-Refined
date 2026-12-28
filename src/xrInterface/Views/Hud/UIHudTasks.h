// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Model/Hud.h"

#include <memory>
#include <optional>

class CUIStatic;
class CUIXml;

// The tasks the player follows, while the key of the tasks is held: the main one, the other one, and the steps of each, no
// more than the upper half of the screen holds and always the one to be done now. Nodes "tasks_main" and "tasks_side" of
// maingame.xml, each with a "sign", an "about" and a "step". A layout without them shows the titles in the nodes "main_task"
// and "secondary_task" of ui_custom_msgs.xml, or the title and the description when there is but one task.
class CUIHudTasks final : public CUIWindow
{
public:
    explicit CUIHudTasks(CUIXml& maingame);

    void Update() override;
    void Draw() override;

    pcstr GetDebugType() override { return "CUIHudTasks"; }

private:
    struct SStep
    {
        CUIStatic* words;
        CUIStatic* sign;
    };
    struct SPlace
    {
        pcstr node;
        CUIStatic* title{};
        CUIStatic* sign{};
        CUIStatic* about{};
        xr_vector<SStep> steps;
        float from{};   // of the title's top
        float first{};  // from it to the first step
        float height{}; // of a step
        bool any{};
    };

    void Load(SPlace& place);
    SStep& Step(SPlace& place, size_t i);
    void ShowTasks();
    void ShowPlain(const xr_vector<const ui::HudTask*>& tasks);
    // Answers where it ends.
    float ShowTask(SPlace& place, const ui::HudTask& task, float top, size_t rows, bool alone);
    void ShowStep(SPlace& place, size_t row, pcstr words, std::optional<ui::HudStepState> state, float top);
    // One left edge for all of it, the widest row in the middle.
    void Centre();
    void Shift(float by);

    std::unique_ptr<CUIXml> m_xml;
    SPlace m_story{"tasks_main"}, m_side{"tasks_side"};
    Frect m_shade{};
    float m_shifted{}; // to the right of the places of the layout
    ui::Binder m_binder;
};
