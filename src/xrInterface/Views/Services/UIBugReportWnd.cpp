// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Services/UIBugReportWnd.h"

#include "xrCore/Tuning.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrInterface/Views/Talk/UIMessageBoxEx.h"
#include "xrServices/BugReportConfig.h"
#include "xrUICore/Buttons/UIButton.h"
#include "xrUICore/Buttons/UICheckButton.h"
#include "xrUICore/EditBox/UIEditBox.h"
#include "xrUICore/ProgressBar/UIProgressBar.h"
#include "xrUICore/Static/UIPadGlyph.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
struct ReportServerData
{
    shared_str works, down, unknown;
    void Read(const Tuning::Section& in)
    {
        in(works, "works");
        in(down, "down");
        in(unknown, "unknown");
    }
};
const Tuning::Table<ReportServerData> g_report_server{"engine_report_server"};

size_t bug_report_length(pcstr value)
{
    std::string_view view(value ? value : "");
    while (!view.empty() && std::isspace(static_cast<u8>(view.front())))
        view.remove_prefix(1);
    while (!view.empty() && std::isspace(static_cast<u8>(view.back())))
        view.remove_suffix(1);
    return view.size();
}

// The question in the look of these windows, the game's own box where a mod took it away.
bool bug_report_box(CUIMessageBoxEx& box, pcstr own, pcstr stock, pcstr words)
{
    if (!box.InitMessageBox(own) && !box.InitMessageBox(stock))
        return false;
    box.SetText(StringTable().translate(words).c_str());
    box.ShowDialog(true);
    return true;
}
} // namespace

CUIBugReportWnd::CUIBugReportWnd(ui::BugReport& model) : CUIDialogWnd(CUIBugReportWnd::GetDebugType()), m_model(model)
{
    m_bWorkInPause = true;
    StayAwake(true);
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
    for (const pcstr part :
        {"main:background", "main:title_label", "main:description_label", "main:server_status_label"})
        UIHelper::CreateStatic(xml, part, this, false);
    m_caption = UIHelper::CreateStatic(xml, "main:caption", this, false);
    m_attachLabel = UIHelper::CreateStatic(xml, "main:attach_label", this, false);

    m_title = UIHelper::CreateEditBox(xml, "main:title", this);
    m_description = UIHelper::CreateEditBox(xml, "main:description", this);
    m_attachDump = UIHelper::CreateCheck(xml, "main:attach_dump", this, false);
    m_submit = ServiceParts::CreateButton(xml, "main:submit", this);
    m_cancel = ServiceParts::CreateButton(xml, "main:cancel", this);
    m_titleCounter = UIHelper::CreateStatic(xml, "main:title_counter", this, false);
    m_descriptionCounter = UIHelper::CreateStatic(xml, "main:description_counter", this, false);
    m_titleScale = UIHelper::CreateProgressBar(xml, "main:title_scale", this, false);
    m_descriptionScale = UIHelper::CreateProgressBar(xml, "main:description_scale", this, false);
    m_serverSign = ServiceParts::CreateSign(xml, "main:server_sign", this);
    m_serverStatus = UIHelper::CreateStatic(xml, "main:server_status", this, false);
    m_status = UIHelper::CreateStatic(xml, "main:status", this, false);
    m_progress = UIHelper::CreateProgressBar(xml, "main:progress", this, false);

    if (m_attachLabel)
        m_attachLabelX = m_attachLabel->GetWndPos().x;
    if (m_attachLabel && m_progress)
    {
        const float line = m_attachLabel->GetWndPos().y + m_attachLabel->GetHeight() * 0.5f;
        m_oneLine = line > m_progress->GetWndPos().y && line < m_progress->GetWndPos().y + m_progress->GetHeight();
    }
    if (m_submit)
    {
        Register(m_submit);
        AddCallback(m_submit, BUTTON_CLICKED, MakeDelegate<&CUIBugReportWnd::OnSubmit>(this));
    }
    if (m_cancel)
    {
        Register(m_cancel);
        AddCallback(m_cancel, BUTTON_CLICKED, MakeDelegate<&CUIBugReportWnd::OnCancel>(this));
    }
    AddInput({.action = kUI_ACTION_1, .words = "st_bug_report_submit",
        .act = [this](int) { OnSubmit(nullptr, nullptr); }, .can = [this] { return m_valid && !m_model.busy; }});

    m_crashPrompt = xr_new<CUIMessageBoxEx>();
    m_crashPrompt->func_on_ok = MakeDelegate<&CUIBugReportWnd::OnCrashPromptYes>(this);
    m_crashPrompt->func_on_no = MakeDelegate<&CUIBugReportWnd::OnCrashPromptNo>(this);
    m_messageBox = xr_new<CUIMessageBoxEx>();
    m_title->SetNextFocusCapturer(m_description);
    m_description->SetNextFocusCapturer(m_title);
    Bind();
    return true;
}

void CUIBugReportWnd::Bind()
{
    m_binder.Bind(m_model.server, this, &CUIBugReportWnd::ShowServer);
    m_binder.Bind(m_model.crash, [this](const xr_string& crash)
    {
        const bool after_crash = !crash.empty();
        ServiceParts::SetWords(m_caption, after_crash ? "st_crash_report_caption" : "st_bug_report_caption");
        ServiceParts::SetWords(m_attachLabel,
            after_crash ? "st_bug_report_crash_dump_attached" : "st_bug_report_attach_dump");
        ShowBusy();
        // without the check its words begin where it stood
        if (m_attachDump && m_attachLabel)
            m_attachLabel->SetWndPos(Fvector2{after_crash ? m_attachDump->GetWndPos().x : m_attachLabelX,
                m_attachLabel->GetWndPos().y});
    });
    m_binder.Bind(m_model.busy, [this](bool) { ShowBusy(); });
    m_binder.Bind(m_model.failure, [this](const xr_string&) { ShowBusy(); });
    m_binder.Bind(m_model.sent, [this](bool sent)
    {
        if (sent)
            ShowSent();
    });
}

void CUIBugReportWnd::ShowManual()
{
    if (!m_model.busy)
        m_model.crash = {};
    ShowDialog(true);
}

void CUIBugReportWnd::ShowCrashReport(pcstr reportPath)
{
    m_model.crash = reportPath ? reportPath : "";
    if (!bug_report_box(
            *m_crashPrompt, "message_box_sys_yes_no", "message_box_yes_no", "st_crash_report_detected_prompt"))
    {
        Msg("! Failed to initialize the crash report confirmation");
        ShowDialog(true);
    }
}

bool CUIBugReportWnd::IsCrashReportPromptShown() const
{
    return m_crashPrompt->IsShown() || (!m_model.crash->empty() && IsShown()) || m_messageBox->IsShown();
}

void CUIBugReportWnd::Show(bool status)
{
    if (status && !m_model.busy)
    {
        m_model.begin();
        m_title->ClearText();
        m_description->ClearText();
        if (m_attachDump)
            m_attachDump->SetCheck(true);
        // with a gamepad the keyboard opens when the field is chosen
        if (!UIPadGlyph::InUse())
            m_title->CaptureFocus(true);
    }
    inherited::Show(status);
    if (status)
    {
        Count();
        m_binder.Show(m_model);
    }
}

void CUIBugReportWnd::Update()
{
    inherited::Update();
    Count();
    m_binder.Show(m_model);
    if (m_model.busy && m_progress)
        ServiceParts::RunScale(*m_progress);
}

void CUIBugReportWnd::SendMessage(CUIWindow* window, s16 message, void* data)
{
    CUIWndCallback::OnEvent(window, message, data);
    inherited::SendMessage(window, message, data);
}

bool CUIBugReportWnd::OnKeyboardAction(int dik, EUIMessages keyboardAction)
{
    if (keyboardAction == WINDOW_KEY_PRESSED && IsBinded(kQUIT, dik) && !m_model.busy)
    {
        OnCancel(nullptr, nullptr);
        return true;
    }
    return inherited::OnKeyboardAction(dik, keyboardAction);
}

CUIWindow* CUIBugReportWnd::PadEntry() { return m_title; }

void CUIBugReportWnd::OnSubmit(CUIWindow*, void*)
{
    if (m_valid && !m_model.busy)
        m_model.send(m_title->GetText(), m_description->GetText(), m_attachDump && m_attachDump->GetCheck());
}

void CUIBugReportWnd::OnCancel(CUIWindow*, void*)
{
    if (m_model.busy)
        return;
    HideDialog();
    m_model.end();
}

void CUIBugReportWnd::OnCrashPromptYes(CUIWindow*, void*) { ShowDialog(true); }

void CUIBugReportWnd::OnCrashPromptNo(CUIWindow*, void*) { m_model.end(); }

void CUIBugReportWnd::ShowServer(ui::ServerState state)
{
    const shared_str& name = state == ui::ServerState::Works ? g_report_server->works :
        state == ui::ServerState::Down                        ? g_report_server->down :
                                                                g_report_server->unknown;
    const u32 color = ServiceParts::Color(name.c_str());
    if (m_serverSign)
        ServiceParts::SetSign(*m_serverSign, SUIShapeStyle::Kind::Globe, color);
    if (!m_serverStatus)
        return;
    ServiceParts::SetWords(m_serverStatus, state == ui::ServerState::Works ? "st_bug_report_server_available" :
            state == ui::ServerState::Down                                 ? "st_bug_report_server_unavailable" :
                                                                             "st_bug_report_server_checking");
    m_serverStatus->SetTextColor(color);
}

void CUIBugReportWnd::ShowBusy()
{
    const bool busy = m_model.busy, failed = !m_model.failure->empty();
    if (m_submit)
    {
        m_submit->Enable(!busy && m_valid);
        m_submit->SetText(StringTable().translate(failed ? "st_update_retry" : "st_bug_report_submit").c_str());
    }
    if (m_cancel)
        m_cancel->Enable(!busy);
    m_title->Enable(!busy);
    m_description->Enable(!busy);
    const bool taken = m_oneLine && (busy || failed);
    if (m_attachLabel)
        m_attachLabel->Show(!taken);
    if (m_attachDump)
    {
        m_attachDump->Enable(!busy);
        m_attachDump->Show(!taken && m_model.crash->empty());
    }
    if (m_serverSign)
        m_serverSign->Show(!(m_oneLine && busy));
    if (m_progress)
        m_progress->Show(busy);
    if (m_status)
    {
        // a layout without the scale says it by words
        m_status->SetText(busy ? StringTable().translate("st_bug_report_sending").c_str() : m_model.failure->c_str());
        m_status->Show(failed || (busy && !m_progress));
    }
}

void CUIBugReportWnd::ShowSent()
{
    HideDialog();
    m_model.end();
    bug_report_box(*m_messageBox, "message_box_sys_ok", "message_box_ok", "st_bug_report_success");
}

void CUIBugReportWnd::Count()
{
    const size_t title = bug_report_length(m_title->GetText());
    const size_t description = bug_report_length(m_description->GetText());
    if (title == m_titleLength && description == m_descriptionLength)
        return;
    m_titleLength = title;
    m_descriptionLength = description;

    const auto scale = [](CUIProgressBar* bar, size_t length, u32 least)
    {
        if (!bar)
            return;
        bar->Show(length < least);
        bar->ForceSetProgressPos(
            100.f * static_cast<float>(std::min<size_t>(length, least)) / static_cast<float>(least));
    };
    scale(m_titleScale, title, ui::BugReport::TitleLeast);
    scale(m_descriptionScale, description, ui::BugReport::DescriptionLeast);
    const auto counter = [](CUIStatic* words, size_t length, u32 most)
    {
        string64 text{};
        xr_sprintf(text, sizeof(text), "%zu/%u", length, most);
        if (words)
            words->SetText(text);
    };
    counter(m_titleCounter, title, BugReportConfig::TitleMaximum);
    counter(m_descriptionCounter, description, BugReportConfig::DescriptionMaximum);

    m_valid = title >= ui::BugReport::TitleLeast && title <= BugReportConfig::TitleMaximum &&
        description >= ui::BugReport::DescriptionLeast && description <= BugReportConfig::DescriptionMaximum;
    ShowBusy();
}
