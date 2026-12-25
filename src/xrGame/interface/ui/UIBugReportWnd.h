// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "interface/ui/UIDialogWnd.h"
#include "xrUICore/Callbacks/UIWndCallback.h"
#include "xrUICore/UIMessages.h"

class CUIWindow;

class CUI3tButton;
class CUICheckButton;
class CUIEditBox;
class CUIMessageBoxEx;
class CUIStatic;

namespace BugReportService
{
enum class Failure : u8;
}

class CUIBugReportWnd final : public CUIDialogWnd, public CUIWndCallback
{
    using inherited = CUIDialogWnd;

public:
    CUIBugReportWnd();
    ~CUIBugReportWnd() override;

    bool Init();
    void ShowManual();
    void ShowCrashReport(pcstr reportPath);
    bool IsCrashReportPromptShown() const;
    void Show(bool status) override;
    void Update() override;
    void SendMessage(CUIWindow* window, s16 message, void* data) override;
    bool OnKeyboardAction(int dik, EUIMessages keyboardAction) override;
    pcstr GetDebugType() override { return "CUIBugReportWnd"; }

private:
    void OnSubmit(CUIWindow*, void*);
    void OnCancel(CUIWindow*, void*);
    void OnCrashPromptYes(CUIWindow*, void*);
    void OnCrashPromptNo(CUIWindow*, void*);
    void OnMessageOk(CUIWindow*, void*);
    void Send(pcstr attachment);
    bool IsBusy() const; // the report is being made or is on its way
    void ShowResult(BugReportService::Failure failure);
    void ClearForm();
    void AcknowledgeCrashReport();
    void UpdateReportMode();
    bool InputIsValid() const;
    void UpdateCounters();

    CUIEditBox* m_title{};
    CUIEditBox* m_description{};
    CUIStatic* m_caption{};
    CUICheckButton* m_attachDump{};
    CUIStatic* m_attachLabel{};
    CUI3tButton* m_submit{};
    CUI3tButton* m_cancel{};
    CUIStatic* m_titleCounter{};
    CUIStatic* m_descriptionCounter{};
    CUIStatic* m_serverStatus{};
    CUIStatic* m_status{};
    CUIMessageBoxEx* m_crashPrompt{};
    CUIMessageBoxEx* m_messageBox{};
    xr_string m_crashReportPath;
    bool m_crashReportMode{};
    bool m_collecting{}; // the running game's report, which goes with the message
    bool m_closeAfterMessage{};
};
