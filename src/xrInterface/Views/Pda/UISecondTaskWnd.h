// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Model/PdaPages.h"
#include "xrInterface/Views/Pda/UIRows.h"
#include "xrUICore/Callbacks/UIWndCallback.h"

class CUI3tButton;
class CUICheckButton;
class CUIXml;

// One line of the list of tasks: a task, or a step of the task above it.
class UITaskListWndItem final : public CUIRow
{
    using inherited = CUIRow;

public:
    UITaskListWndItem() : CUIRow("UITaskListWndItem") {}

    void Init(CUIXml& xml, pcstr path);
    void Show(const ui::TaskView& task, const ui::StepView* step);
    using CUIWindow::Show;

    // The buttons of the layouts that have them.
    std::function<void()> to_map;
    std::function<void(bool)> mark;

    void SendMessage(CUIWindow* pWnd, s16 msg, void* pData) override;
    void OnFocusReceive() override;
    void OnFocusLost() override;
    void Update() override;
    // After the cursor has stood on it for a while; false: it left.
    std::function<void(bool)> hint;
    pcstr GetDebugType() override { return "UITaskListWndItem"; }

private:
    void ShowTask(const ui::TaskView& task);
    void ShowStep(const ui::TaskView& task, const ui::StepView& step);
    void ForgetHint();

    std::pair<shared_str, u16> m_of; // the task and its step

    CUIStatic* m_story{};
    CUIStatic* m_name{};
    CUIShape* m_new{};
    CUI3tButton* m_btn_focus{};
    CUICheckButton* m_btn_view{};

    CUIShape* m_sign{};
    CUIStatic* m_words{};
    CUIStatic* m_words_now{}; // of the step in progress
    CUIStatic* m_place{}; // the mark on the map; dim while it is not shown there

    u32 m_color_active{}, m_color_unread{}, m_color_read{};
    float m_task_height{}, m_step_height{};
    u32 m_over{}; // since when the cursor stands here
    bool m_hinted{};
};

// The sheet with all the tasks and their steps, over the map.
class UITaskListWnd final : public CUIWindow, public CUIWndCallback
{
    using inherited = CUIWindow;

public:
    UITaskListWnd() : CUIWindow("UITaskListWnd") { StayAwake(true); }

    void init_from_xml(CUIXml& xml, pcstr path);
    void ShowOnlySecondaryTasks(bool only) { m_only_side = only; }

    // A task and its step; 0: the task itself.
    using Act = std::function<void(const shared_str&, u16)>;
    Act choose, to_map;
    std::function<void(const shared_str&, u16, bool)> mark;
    // Null: what was told is told no longer.
    std::function<void(const shared_str&, u16, CUIWindow*)> hint;

    void Show(bool status) override;
    // The keys and the focus are the sheet's while it is open and its page is seen.
    void TakeKeys(bool take);
    void Update() override;
    bool OnMouseAction(float x, float y, EUIMessages mouse_action) override;
    bool ScrollAt(const Fvector2& at, float by) override;
    void SendMessage(CUIWindow* pWnd, s16 msg, void* pData) override;
    pcstr GetDebugType() override { return "UITaskListWnd"; }

private:
    struct Line
    {
        size_t task;
        int step; // -1: the task itself
    };

    void ShowTasks();
    void FillRow(UITaskListWndItem& row, int number);
    void OnClose(CUIWindow*, void*) { Show(false); }

    ui::Binder m_binder;
    CUIXml* m_xml{};
    CUIRows* m_rows{};
    CUIStatic* m_counter{};
    xr_vector<Line> m_lines; // the places in the model
    bool m_only_side{};
};
