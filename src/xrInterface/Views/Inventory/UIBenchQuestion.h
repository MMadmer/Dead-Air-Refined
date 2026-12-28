// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the technician asks before he starts: the picture of what is asked of, the words of the scripts and two buttons.
// The window is as high as its words; the answer that costs nothing has the focus.
#pragma once

#include "xrInterface/Model/Workshop.h"
#include "xrInterface/Stage/UIDialogWnd.h"

class CUI3tButton;
class CUIBenchPicture;
class CUIStatic;

class CUIBenchQuestion final : public CUIDialogWnd
{
    using inherited = CUIDialogWnd;

public:
    explicit CUIBenchQuestion(ui::Workshop& model);

    // <question><shade/><install/><repair/></question>: a window for each of the two questions.
    void Init(CUIXml& xml, pcstr path);
    void Ask(const ui::BenchQuestion& question);

    void SendMessage(CUIWindow* window, s16 msg, void* data) override;
    bool OnKeyboardAction(int dik, EUIMessages keyboard_action) override;
    CUIWindow* PadEntry() override;
    pcstr BackWords() const override { return nullptr; } // its buttons carry their signs
    bool NeedCenterCursor() const override { return false; }
    pcstr GetDebugType() override { return "CUIBenchQuestion"; }

private:
    struct Pane
    {
        CUIWindow* window{};
        // They grow with the window: the glass and the steel round it.
        xr_vector<CUIStatic*> tall;
        CUIStatic* foot{};
        CUIBenchPicture* thing{};
        CUIStatic* upgrade{}; // its picture
        // One under another, each `gap` below what is above it.
        CUIStatic *words{}, *name{}, *note{}, *price{};
        CUI3tButton *yes{}, *no{}, *ok{};
        float gap{}, foot_room{}, least{};
    };

    void Read(CUIXml& xml, pcstr path, Pane& pane);
    void Arrange(Pane& pane);

    ui::Workshop& m_model;
    Pane m_install, m_repair;
    Pane* m_shown{};
};
