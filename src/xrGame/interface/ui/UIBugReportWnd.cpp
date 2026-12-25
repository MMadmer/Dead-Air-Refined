// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "interface/ui/UIBugReportWnd.h"
#include "xrUICore/Static/UIShape.h"
#include "xrServices/BugReportConfig.h"
#include "xrServices/BugReportService.h"
#include "interface/ui/UIHelper.h"
#include "interface/ui/UIMessageBoxEx.h"
#include "interface/ui/UIXmlInit.h"
#include "xrCore/Debug/CrashReport.h"
#include "xrEngine/xr_input.h"
#include "xrUICore/Buttons/UI3tButton.h"
#include "xrUICore/Buttons/UICheckButton.h"
#include "xrUICore/EditBox/UIEditBox.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/Buttons/UIButton.h"
#include "xrUICore/EditBox/UICustomEdit.h"
#include "xrUICore/Windows/UIWindow.h"
#include "xrUICore/XML/UIXmlInitBase.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
size_t trimmed_length(pcstr value)
{
    if (!value)
        return 0;

    const unsigned char* begin = reinterpret_cast<const unsigned char*>(value);
    while (*begin && std::isspace(*begin))
        ++begin;

    const unsigned char* end = begin + xr_strlen(reinterpret_cast<pcstr>(begin));
    while (end != begin && std::isspace(end[-1]))
        --end;
    return static_cast<size_t>(end - begin);
}
}

namespace
{
// a colour of ui_theme.xml, or the old one where the theme has none
u32 theme_color(pcstr name, u32 fallback)
{
    u32 color = fallback;
    UITheme::Color(name, color);
    return color;
}
} // namespace

CUIBugReportWnd::CUIBugReportWnd() : CUIDialogWnd(CUIBugReportWnd::GetDebugType())
{
    m_bWorkInPause = true;
}

CUIBugReportWnd::~CUIBugReportWnd()
{
    if (m_crashPrompt && m_crashPrompt->IsShown())
        m_crashPrompt->HideDialog();
    if (m_messageBox && m_messageBox->IsShown())
        m_messageBox->HideDialog();
    xr_delete(m_crashPrompt);
    xr_delete(m_messageBox);
}

bool CUIBugReportWnd::Init()
{
    CUIXml xml;
    if (!xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "ui_bug_report.xml", false))
        return false;

    CUIXmlInit::InitWindow(xml, "main", 0, this);
    // the layout's own plates, shades and separators (auto_static), under everything else
    CUIXmlInit::InitAutoStaticGroup(xml, "main", 0, this);
    UIHelper::CreateStatic(xml, "main:background", this);
    m_caption = UIHelper::CreateStatic(xml, "main:caption", this);
    UIHelper::CreateStatic(xml, "main:title_label", this);
    UIHelper::CreateStatic(xml, "main:description_label", this);
    m_attachLabel = UIHelper::CreateStatic(xml, "main:attach_label", this);
    UIHelper::CreateStatic(xml, "main:server_status_label", this);

    m_title = UIHelper::CreateEditBox(xml, "main:title", this);
    m_description = UIHelper::CreateEditBox(xml, "main:description", this);
    m_attachDump = UIHelper::CreateCheck(xml, "main:attach_dump", this);
    m_submit = UIHelper::Create3tButton(xml, "main:submit", this);
    m_cancel = UIHelper::Create3tButton(xml, "main:cancel", this);
    m_titleCounter = UIHelper::CreateStatic(xml, "main:title_counter", this);
    m_descriptionCounter = UIHelper::CreateStatic(xml, "main:description_counter", this);
    m_serverStatus = UIHelper::CreateStatic(xml, "main:server_status", this);
    m_status = UIHelper::CreateStatic(xml, "main:status", this);

    m_submit->SetWindowName("submit");
    m_cancel->SetWindowName("cancel");
    Register(m_submit);
    Register(m_cancel);
    AddCallback(m_submit, BUTTON_CLICKED, MakeDelegate<&CUIBugReportWnd::OnSubmit>(this));
    AddCallback(m_cancel, BUTTON_CLICKED, MakeDelegate<&CUIBugReportWnd::OnCancel>(this));

    m_crashPrompt = xr_new<CUIMessageBoxEx>();
    m_crashPrompt->func_on_ok = MakeDelegate<&CUIBugReportWnd::OnCrashPromptYes>(this);
    m_crashPrompt->func_on_no = MakeDelegate<&CUIBugReportWnd::OnCrashPromptNo>(this);
    m_messageBox = xr_new<CUIMessageBoxEx>();
    m_messageBox->func_on_ok = MakeDelegate<&CUIBugReportWnd::OnMessageOk>(this);
    m_title->SetNextFocusCapturer(m_description);
    m_description->SetNextFocusCapturer(m_title);
    return true;
}

void CUIBugReportWnd::ShowManual()
{
    m_crashReportMode = false;
    m_crashReportPath.clear();
    ShowDialog(true);
}

void CUIBugReportWnd::ShowCrashReport(pcstr reportPath)
{
    m_crashReportMode = true;
    m_crashReportPath = reportPath ? reportPath : "";
    // the question in the palette of these windows, the game's own box where a mod took it away
    if (!m_crashPrompt->InitMessageBox("message_box_sys_yes_no") && !m_crashPrompt->InitMessageBox("message_box_yes_no"))
    {
        Msg("! Failed to initialize the crash report confirmation");
        ShowDialog(true);
        return;
    }

    m_crashPrompt->SetText(StringTable().translate("st_crash_report_detected_prompt").c_str());
    m_crashPrompt->ShowDialog(true);
}

bool CUIBugReportWnd::IsCrashReportPromptShown() const
{
    return m_crashReportMode && ((m_crashPrompt && m_crashPrompt->IsShown()) || IsShown() ||
        (m_messageBox && m_messageBox->IsShown()));
}

void CUIBugReportWnd::Show(bool status)
{
    if (status && !IsBusy())
    {
        BugReportService::Reset();
        BugReportService::CheckAvailability();
        ClearForm();
        UpdateReportMode();
        m_closeAfterMessage = false;
        m_title->CaptureFocus(true);
    }
    inherited::Show(status);
    if (!status)
    {
        m_collecting = false;
        m_crashReportMode = false;
        m_crashReportPath.clear();
    }
}

void CUIBugReportWnd::Update()
{
    inherited::Update();
    UpdateCounters();

    const BugReportService::Availability availability = BugReportService::GetAvailability();
    if (availability == BugReportService::Availability::Checking)
    {
        m_serverStatus->SetText(StringTable().translate("st_bug_report_server_checking").c_str());
        m_serverStatus->SetTextColor(theme_color("sys_warn", color_rgba(230, 200, 80, 255)));
    }
    else if (availability == BugReportService::Availability::Available)
    {
        m_serverStatus->SetText(StringTable().translate("st_bug_report_server_available").c_str());
        m_serverStatus->SetTextColor(theme_color("sys_good", color_rgba(100, 220, 100, 255)));
    }
    else
    {
        m_serverStatus->SetText(StringTable().translate("st_bug_report_server_unavailable").c_str());
        m_serverStatus->SetTextColor(theme_color("sys_bad", color_rgba(230, 80, 80, 255)));
    }

    if (m_collecting && CrashReporter::GetSession() != CrashReporter::Session::Writing)
    {
        m_collecting = false;
        if (CrashReporter::GetSession() == CrashReporter::Session::Written)
            Send(CrashReporter::LatestReportPath());
        else
            ShowResult(BugReportService::Failure::Dump);
    }

    const BugReportService::State state = BugReportService::GetState();
    const bool busy = IsBusy();
    m_submit->Enable(!busy && InputIsValid());
    m_cancel->Enable(!busy);
    m_title->Enable(!busy);
    m_description->Enable(!busy);
    m_attachDump->Enable(!busy && !m_crashReportMode);
    const pcstr status = m_collecting ? "st_bug_report_collecting" : "st_bug_report_sending";
    m_status->SetText(busy ? StringTable().translate(status).c_str() : "");

    if (state == BugReportService::State::Succeeded)
    {
        BugReportService::Reset();
        AcknowledgeCrashReport();
        HideDialog();
        ShowResult(BugReportService::Failure::None);
    }
    else if (state == BugReportService::State::Failed)
    {
        BugReportService::Reset();
        ShowResult(BugReportService::GetFailure());
    }
}

void CUIBugReportWnd::SendMessage(CUIWindow* window, s16 message, void* data)
{
    CUIWndCallback::OnEvent(window, message, data);
    inherited::SendMessage(window, message, data);
}

bool CUIBugReportWnd::OnKeyboardAction(int dik, EUIMessages keyboardAction)
{
    if (keyboardAction == WINDOW_KEY_PRESSED && IsBinded(kQUIT, dik) && !IsBusy())
    {
        AcknowledgeCrashReport();
        HideDialog();
        return true;
    }
    return inherited::OnKeyboardAction(dik, keyboardAction);
}

void CUIBugReportWnd::OnSubmit(CUIWindow*, void*)
{
    if (!InputIsValid() || IsBusy())
        return;

    if (m_crashReportMode || !m_attachDump->GetCheck())
        Send(m_crashReportPath.c_str());
    // (One the console asked for is as good.)
    else if (CrashReporter::GetSession() == CrashReporter::Session::Writing || CrashReporter::BeginSession())
        m_collecting = true;
    else
        ShowResult(BugReportService::Failure::Dump);
}

void CUIBugReportWnd::Send(pcstr attachment)
{
    BugReportService::Submit(m_title->GetText(), m_description->GetText(), attachment);
}

bool CUIBugReportWnd::IsBusy() const
{
    return m_collecting || BugReportService::GetState() == BugReportService::State::Sending;
}

void CUIBugReportWnd::OnCancel(CUIWindow*, void*)
{
    if (!IsBusy())
    {
        AcknowledgeCrashReport();
        HideDialog();
    }
}

void CUIBugReportWnd::OnCrashPromptYes(CUIWindow*, void*)
{
    if (m_crashReportMode)
        ShowDialog(true);
}

void CUIBugReportWnd::OnCrashPromptNo(CUIWindow*, void*)
{
    AcknowledgeCrashReport();
    m_crashReportMode = false;
    m_crashReportPath.clear();
}

void CUIBugReportWnd::OnMessageOk(CUIWindow*, void*)
{
    if (m_closeAfterMessage)
    {
        ClearForm();
        HideDialog();
    }
    m_closeAfterMessage = false;
}

void CUIBugReportWnd::ShowResult(BugReportService::Failure failure)
{
    m_closeAfterMessage = failure == BugReportService::Failure::None;
    if (!m_messageBox->InitMessageBox("message_box_sys_ok") && !m_messageBox->InitMessageBox("message_box_ok"))
        return;

    if (m_closeAfterMessage)
        m_messageBox->SetText(StringTable().translate("st_bug_report_success").c_str());
    else
    {
        string512 text{};
        xr_sprintf(text, StringTable().translate("st_bug_report_failed").c_str(),
            StringTable().translate(BugReportService::Advice(failure)).c_str());
        m_messageBox->SetText(text);
    }
    m_messageBox->ShowDialog(true);
}

void CUIBugReportWnd::ClearForm()
{
    m_title->ClearText();
    m_description->ClearText();
    m_attachDump->SetCheck(true);
    m_status->SetText("");
    UpdateCounters();
}

void CUIBugReportWnd::AcknowledgeCrashReport()
{
    if (!m_crashReportMode || m_crashReportPath.empty())
        return;
    if (!CrashReporter::MarkCrashReportHandled(m_crashReportPath.c_str()))
        Msg("! Failed to mark the crash report as handled");
}

void CUIBugReportWnd::UpdateReportMode()
{
    const pcstr caption = m_crashReportMode ? "st_crash_report_caption" : "st_bug_report_caption";
    m_caption->SetText(StringTable().translate(caption).c_str());
    m_attachDump->Show(!m_crashReportMode);
    const pcstr label = m_crashReportMode ? "st_bug_report_crash_dump_attached" : "st_bug_report_attach_dump";
    m_attachLabel->SetText(StringTable().translate(label).c_str());

    Fvector2 position = m_attachLabel->GetWndPos();
    position.x = m_crashReportMode ? m_attachDump->GetWndPos().x : m_attachDump->GetWndPos().x + 30.f;
    m_attachLabel->SetWndPos(position);
    m_attachLabel->SetWidth(m_crashReportMode ? 310.f : 280.f);
}

bool CUIBugReportWnd::InputIsValid() const
{
    const size_t titleLength = trimmed_length(m_title->GetText());
    const size_t descriptionLength = trimmed_length(m_description->GetText());
    return titleLength >= 5 && titleLength <= BugReportConfig::TitleMaximum &&
        descriptionLength >= 20 && descriptionLength <= BugReportConfig::DescriptionMaximum;
}

void CUIBugReportWnd::UpdateCounters()
{
    string64 counter{};
    xr_sprintf(counter, sizeof(counter), "%zu/%u", xr_strlen(m_title->GetText()), BugReportConfig::TitleMaximum);
    m_titleCounter->SetText(counter);
    xr_sprintf(counter, sizeof(counter), "%zu/%u", xr_strlen(m_description->GetText()), BugReportConfig::DescriptionMaximum);
    m_descriptionCounter->SetText(counter);
}
