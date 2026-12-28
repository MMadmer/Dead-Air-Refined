// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Services/UIUpdateWnd.h"

#include "xrCore/ProductVersion.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrServices/UpdateService.h"
#include "xrUICore/Buttons/UIButton.h"
#include "xrUICore/ProgressBar/UIProgressBar.h"
#include "xrUICore/ScrollView/UIScrollView.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/XML/xrUIXmlParser.h"

CUIUpdateWnd::CUIUpdateWnd() : CUIDialogWnd(CUIUpdateWnd::GetDebugType())
{
    m_bWorkInPause = true;
    StayAwake(true);
}

bool CUIUpdateWnd::Init()
{
    CUIXml xml;
    if (!xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "ui_update.xml", false))
        return false;

    CUIXmlInit::InitWindow(xml, "main", 0, this);
    UIHelper::CreateStatic(xml, "main:background", this, false);
    m_caption = UIHelper::CreateStatic(xml, "main:caption", this, false);
    m_installed = UIHelper::CreateStatic(xml, "main:installed", this, false);
    m_version = UIHelper::CreateStatic(xml, "main:version", this, false);
    m_message = UIHelper::CreateStatic(xml, "main:message", this, false);
    m_size = UIHelper::CreateStatic(xml, "main:size", this, false);
    m_theme = UIHelper::CreateStatic(xml, "main:theme", this, false);
    m_changes.Init(xml, this);
    m_progressText = UIHelper::CreateStatic(xml, "main:progress_text", this, false);
    m_error = UIHelper::CreateStatic(xml, "main:error", this, false);
    m_progress = UIHelper::CreateProgressBar(xml, "main:progress", this, false);
    m_action = ServiceParts::CreateButton(xml, "main:action", this);
    m_cancel = ServiceParts::CreateButton(xml, "main:cancel", this);
    m_close = ServiceParts::CreateButton(xml, "main:close", this);

    if (m_theme)
        m_themeTop = m_theme->GetWndPos().y;
    if (const CUIScrollView* list = m_changes.View())
    {
        m_listTop = list->GetWndPos().y;
        m_listBottom = m_listTop + list->GetHeight();
    }
    if (m_installed)
        m_installed->SetText(DeadAirRefined::Version);

    if (m_action)
    {
        Register(m_action);
        AddCallback(m_action, BUTTON_CLICKED, MakeDelegate<&CUIUpdateWnd::OnAction>(this));
    }
    for (CUIButton* button : {m_cancel, m_close})
        if (button)
        {
            Register(button);
            AddCallback(button, BUTTON_CLICKED, MakeDelegate<&CUIUpdateWnd::OnCancel>(this));
        }
    Follow(ui::release());
    return true;
}

void CUIUpdateWnd::Follow(ui::Release& model)
{
    m_model = &model;
    m_binder.Clear();
    m_binder.Bind(model.version, this, &CUIUpdateWnd::ShowVersion);
    m_binder.Bind(model.theme, [this](const xr_string& theme)
    {
        if (!m_theme)
            return;
        m_theme->SetText(theme.c_str());
        m_theme->Show(!theme.empty());
    });
    m_binder.Bind(model.changes, [this](const xr_string& changes) { m_changes.Set(changes); });
    m_binder.Bind(model.failure, [this](const xr_string& failure)
    {
        if (m_error)
            m_error->SetText(failure.c_str());
    });
    m_binder.Bind(model.stage, this, &CUIUpdateWnd::ShowStage);
    m_binder.Bind(model.load, this, &CUIUpdateWnd::ShowLoad);
}

void CUIUpdateWnd::Show(bool status)
{
    inherited::Show(status);
    if (status)
        m_binder.Show(*m_model);
    else if (m_preview)
    {
        Follow(ui::release());
        m_preview.reset();
    }
}

void CUIUpdateWnd::Update()
{
    inherited::Update();
    m_binder.Show(*m_model);
}

void CUIUpdateWnd::Preview(const UpdateService::Snapshot& snapshot)
{
    auto model = std::make_unique<ui::Release>();
    model->Fill(snapshot);
    Follow(*model);
    m_preview = std::move(model);
    m_binder.Show(*m_model);
}

void CUIUpdateWnd::SendMessage(CUIWindow* window, s16 message, void* data)
{
    CUIWndCallback::OnEvent(window, message, data);
    inherited::SendMessage(window, message, data);
}

bool CUIUpdateWnd::OnKeyboardAction(int dik, EUIMessages keyboardAction)
{
    if (keyboardAction == WINDOW_KEY_PRESSED && IsBinded(kQUIT, dik) && CanDismiss())
    {
        OnCancel(nullptr, nullptr);
        return true;
    }
    return inherited::OnKeyboardAction(dik, keyboardAction);
}

CUIWindow* CUIUpdateWnd::PadEntry() { return m_action && m_action->IsShown() ? m_action : m_cancel; }

void CUIUpdateWnd::OnAction(CUIWindow*, void*)
{
    if (m_preview)
        HideDialog();
    else if (m_model->stage == ui::UpdateStage::Ready)
        m_model->apply();
    else if (m_model->stage != ui::UpdateStage::Loading)
        m_model->download();
}

void CUIUpdateWnd::OnCancel(CUIWindow*, void*)
{
    if (!m_preview && !CanDismiss())
    {
        m_model->stop();
        return;
    }
    m_model->dismiss();
    HideDialog();
}

void CUIUpdateWnd::ShowVersion(const xr_string& version)
{
    if (m_version)
        m_version->SetText(version.c_str());
}

void CUIUpdateWnd::ShowStage(ui::UpdateStage stage)
{
    using ui::UpdateStage;
    const bool offer = stage == UpdateStage::Offer, loading = stage == UpdateStage::Loading;
    const bool ready = stage == UpdateStage::Ready, failed = stage == UpdateStage::Failed;

    ServiceParts::SetWords(m_caption, offer ? "st_update_available_caption" : "st_update_progress_caption");
    if (m_message)
    {
        if (ready)
            ServiceParts::SetWords(m_message, "st_update_ready");
        else
            m_message->SetText(StringTable().Format("st_update_available_message", DeadAirRefined::Version,
                m_model->version->c_str()).c_str());
        m_message->Show(offer || ready);
    }
    if (m_progress)
    {
        m_progress->Show(!offer);
        ServiceParts::SetScaleColor(*m_progress, ServiceParts::Color(failed ? "bad" : "accent"));
    }
    if (m_progressText)
        m_progressText->Show(loading || ready);
    if (m_error)
        m_error->Show(failed);

    if (m_action)
    {
        m_action->SetText(StringTable().translate(ready ? "st_update_restart" :
            failed ? "st_update_retry" : "st_update_download").c_str());
        m_action->Show(!loading);
    }
    // While it is on its way the way out is to stop it; a layout without the cross has one button for both.
    if (m_cancel)
    {
        m_cancel->SetText(StringTable().translate(loading ? "st_mods_cancel" : "st_mods_later").c_str());
        m_cancel->Show(loading || !m_close);
    }
    if (m_close)
        m_close->Show(!loading);

    // the line of a failure stands where the list begins
    const float down = failed && m_error && m_theme && m_error->GetWndPos().y < m_themeTop ? m_error->GetHeight() : 0.f;
    if (m_theme)
        m_theme->SetWndPos(Fvector2{m_theme->GetWndPos().x, m_themeTop + down});
    if (CUIScrollView* list = m_changes.View())
    {
        // the first layouts had the list and the scale in one place
        if (!m_version)
            list->Show(offer);
        list->SetWndPos(Fvector2{list->GetWndPos().x, m_listTop + down});
        list->SetHeight(m_listBottom - m_listTop - down);
        list->ForceUpdate();
    }
}

void CUIUpdateWnd::ShowLoad(const ui::DownloadView& load)
{
    if (m_progress)
        m_progress->ForceSetProgressPos(static_cast<float>(load.percent));
    // after a failure for want of room the scale is that of the disk
    if (m_model->stage == ui::UpdateStage::Failed)
        return;
    if (m_size)
        m_size->SetText(load.total ? ui::SizeText(load.total).c_str() : "");
    if (m_progressText)
        m_progressText->SetText(StringTable().Format("st_update_progress",
            static_cast<double>(load.done) / (1024.0 * 1024.0),
            static_cast<double>(load.total) / (1024.0 * 1024.0)).c_str());
}
