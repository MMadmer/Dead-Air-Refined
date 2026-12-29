// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Model/PdaPages.h"
#include "xrInterface/Views/Pda/UIPdaPage.h"
#include "xrInterface/Views/Pda/UIRows.h"
#include "xrUICore/Callbacks/UIWndCallback.h"
#include "xrUICore/XML/xrUIXmlParser.h"

class CUI3tButton;
class CUIMapFilters;
class CUIMapWnd;
class UIHint;
class UIMapLegend;
class UITaskListWnd;

// The task the player follows, over the map: its name and the step in progress.
class CUITaskItem final : public CUIRow
{
    using inherited = CUIRow;

public:
    CUITaskItem() : CUIRow("CUITaskItem") {}

    void Init(CUIXml& xml, pcstr path);
    // Null: there is none.
    void ShowTask(const ui::TaskView* task);
    [[nodiscard]] const shared_str& Task() const { return m_task; }

    std::function<void(bool)> hint;
    void Update() override;
    void OnFocusReceive() override;
    void OnFocusLost() override;
    pcstr GetDebugType() override { return "CUITaskItem"; }

private:
    void ForgetHint();

    CUIStatic* m_icon{};
    CUIStatic* m_icon_over{};
    CUIStatic* m_caption{};
    CUIShape* m_sign{};
    CUIStatic* m_step{}; // the words of the step
    shared_str m_task;
    float m_caption_width{}, m_step_gap{};
    u32 m_hint_wait{500}, m_over{};
    bool m_hinted{};
};

// The page of the tasks: the map, what is shown on it and the sheet with all the tasks.
class CUITaskWnd final : public CUIPdaPage, public CUIWndCallback
{
    using inherited = CUIPdaPage;

public:
    explicit CUITaskWnd(UIHint* hint);
    ~CUITaskWnd() override;

    bool Init();
    void ReloadTaskInfo();
    void DrawHint();
    void Switch_ShowMapLegend() const;
    void Show_TaskListWnd(bool status) const;

    [[nodiscard]] bool IsTreasuresEnabled() const;
    [[nodiscard]] bool IsQuestNpcsEnabled() const;
    [[nodiscard]] bool IsSecondaryTasksEnabled() const;
    [[nodiscard]] bool IsPrimaryObjectsEnabled() const;
    void TreasuresEnabled(bool enable);
    void QuestNpcsEnabled(bool enable);
    void SecondaryTasksEnabled(bool enable);
    void PrimaryObjectsEnabled(bool enable);

    // The stick moves the map while no sheet lies over it.
    [[nodiscard]] bool PointsFreely() const;

    void Show(bool status) override;
    void Update() override;
    void SendMessage(CUIWindow* pWnd, s16 msg, void* pData) override;
    bool OnKeyboardAction(int dik, EUIMessages keyboard_action) override;
    bool OnControllerAction(int axis, const ControllerAxisState& state, EUIMessages controller_action) override;
    bool IsUsingCursorRightNow() const override { return true; }
    pcstr GetDebugType() override { return "CUITaskWnd"; }

    UIHint* hint_wnd;

private:
    xr_vector<SInputRow> Inputs() override;
    void InitItem(CUITaskItem*& item, pcstr node);
    void ShowTasks();
    void GiveRow(bool given);
    void ShowIndex(const ui::TaskView* followed);
    // Puts the map on the place of the task, or of its step.
    void GoTo(const shared_str& task, u16 step);
    void TellOf(const shared_str& task, u16 step, CUIWindow* owner);
    void OnStory(CUIWindow*, void*) { GoTo(m_story->Task(), 0); }
    void OnSide(CUIWindow*, void*) { GoTo(m_side->Task(), 0); }
    void OnList(CUIWindow*, void*);

    CUIXml m_xml;
    ui::Binder m_binder;
    xr_vector<std::pair<shared_str, u16>> m_steps; // of the tasks, when the marks were last chosen

    CUIMapWnd* m_map{};
    CUIMapFilters* m_filters{};
    UITaskListWnd* m_list{};
    UIMapLegend* m_legend{};
    CUITaskItem* m_story{};
    bool m_story_pushes{}, m_story_row{};
    CUITaskItem* m_side{};
    CUI3tButton* m_btn_focus{};
    CUI3tButton* m_btn_focus2{};
    CUIStatic* m_index{};
};
