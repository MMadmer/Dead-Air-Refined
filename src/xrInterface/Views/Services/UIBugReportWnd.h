// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrInterface/Model/Services.h"
#include "xrInterface/Stage/UIDialogWnd.h"
#include "xrInterface/Views/Services/ServiceParts.h"
#include "xrUICore/Callbacks/UIWndCallback.h"
#include "xrUICore/UIMessages.h"

class CUICheckButton;
class CUIEditBox;
class CUIMessageBoxEx;

class CUIBugReportWnd final : public CUIDialogWnd, public CUIWndCallback
{
    using inherited = CUIDialogWnd;

public:
    explicit CUIBugReportWnd(ui::BugReport& model = ui::bug_report());
    ~CUIBugReportWnd() override;

    bool Init();
    void ShowManual();
    void ShowCrashReport(pcstr reportPath);
    bool IsCrashReportPromptShown() const;
    void Show(bool status) override;
    void Update() override;
    void SendMessage(CUIWindow* window, s16 message, void* data) override;
    bool OnKeyboardAction(int dik, EUIMessages keyboardAction) override;
    CUIWindow* PadEntry() override;
    pcstr BackWords() const override { return m_model.busy ? nullptr : inherited::BackWords(); }
    pcstr GetDebugType() override { return "CUIBugReportWnd"; }

private:
    void Bind();
    void OnSubmit(CUIWindow*, void*);
    void OnCancel(CUIWindow*, void*);
    void OnCrashPromptYes(CUIWindow*, void*);
    void OnCrashPromptNo(CUIWindow*, void*);
    void ShowServer(ui::ServerState state);
    void ShowBusy();
    void ShowSent();
    void Count(); // what is written, whenever it changed

    CUIStatic* m_caption{};
    CUIEditBox* m_title{};
    CUIEditBox* m_description{};
    CUIStatic* m_titleCounter{};
    CUIStatic* m_descriptionCounter{};
    CUIProgressBar* m_titleScale{};
    CUIProgressBar* m_descriptionScale{};
    CUICheckButton* m_attachDump{};
    CUIStatic* m_attachLabel{};
    float m_attachLabelX{};
    bool m_oneLine{}; // how the sending goes stands where the check does
    CUIStatic* m_serverSign{};
    CUIStatic* m_serverStatus{};
    CUIStatic* m_status{};
    CUIProgressBar* m_progress{};
    CUIButton* m_submit{};
    CUIButton* m_cancel{};
    CUIMessageBoxEx* m_crashPrompt{};
    CUIMessageBoxEx* m_messageBox{};
    size_t m_titleLength{size_t(-1)}, m_descriptionLength{size_t(-1)};
    bool m_valid{};

    ui::BugReport& m_model;
    ui::Binder m_binder;
};
