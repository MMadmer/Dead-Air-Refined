// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Services/UIContentWnd.h"

#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrServices/ContentService.h"
#include "xrUICore/Buttons/UIButton.h"
#include "xrUICore/ProgressBar/UIProgressBar.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/XML/xrUIXmlParser.h"

CUIContentWnd::CUIContentWnd() : CUIDialogWnd(CUIContentWnd::GetDebugType())
{
    m_bWorkInPause = true;
    StayAwake(true);
}

bool CUIContentWnd::Init()
{
    CUIXml xml;
    if (!xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "ui_content.xml", false))
        return false;

    CUIXmlInit::InitWindow(xml, "main", 0, this);
    UIHelper::CreateStatic(xml, "main:background", this, false);
    m_picture = UIHelper::CreateNormalWindow(xml, "main:picture", this, false);
    m_caption = UIHelper::CreateStatic(xml, "main:caption", this, false);
    m_message = UIHelper::CreateStatic(xml, "main:message", this, false);
    m_size = UIHelper::CreateStatic(xml, "main:size", this, false);
    m_progressText = UIHelper::CreateStatic(xml, "main:progress_text", this, false);
    m_progress = UIHelper::CreateProgressBar(xml, "main:progress", this, false);
    m_error = UIHelper::CreateStatic(xml, "main:error", this, false);
    m_action = ServiceParts::CreateButton(xml, "main:action", this);
    m_exit = ServiceParts::CreateButton(xml, "main:exit", this);
    m_buttons.Init(m_action, m_exit);

    // The first layouts have no picture and keep their size.
    if (m_picture && m_size && m_error && m_progress && m_action)
    {
        const float line = m_size->GetWndPos().y, scale = m_progress->GetWndPos().y;
        m_folds.Init(*this);
        m_pictureFold = m_folds.Add(m_picture->GetWndPos().y, m_picture->GetWndPos().y + m_picture->GetHeight());
        m_lineFold = m_folds.Add(line, scale);
        m_scaleFold = m_folds.Add(scale, m_action->GetWndPos().y);
    }

    if (m_action)
    {
        Register(m_action);
        AddCallback(m_action, BUTTON_CLICKED, MakeDelegate<&CUIContentWnd::OnAction>(this));
    }
    if (m_exit)
    {
        Register(m_exit);
        AddCallback(m_exit, BUTTON_CLICKED, MakeDelegate<&CUIContentWnd::OnExit>(this));
    }
    Follow(ui::content_files());
    return true;
}

void CUIContentWnd::Follow(ui::ContentFiles& model)
{
    m_model = &model;
    m_binder.Clear();
    m_binder.Bind(model.missing, [this](u64 bytes)
    {
        if (m_size)
            m_size->SetText(bytes ?
                    StringTable().Format("st_content_size", static_cast<double>(bytes) / (1024.0 * 1024.0)).c_str() :
                    "");
        ShowLines();
    });
    m_binder.Bind(model.stage, this, &CUIContentWnd::ShowStage);
    m_binder.Bind(model.failure, [this](const xr_string& failure)
    {
        if (m_error && m_model->stage != ui::ContentStage::Lost)
            m_error->SetText(failure.c_str());
        ShowLines();
    });
    m_binder.Bind(model.load, [this](const ui::DownloadView& load)
    {
        if (m_progress && !m_running)
            m_progress->ForceSetProgressPos(static_cast<float>(load.percent));
        if (m_progressText)
            m_progressText->SetText(StringTable().Format("st_update_progress",
                static_cast<double>(load.done) / (1024.0 * 1024.0),
                static_cast<double>(load.total) / (1024.0 * 1024.0)).c_str());
    });
}

void CUIContentWnd::Show(bool status)
{
    inherited::Show(status);
    if (status)
        m_binder.Show(*m_model);
    else if (m_preview)
    {
        Follow(ui::content_files());
        m_preview.reset();
    }
}

void CUIContentWnd::Update()
{
    inherited::Update();
    m_binder.Show(*m_model);
    if (m_running && m_progress)
        ServiceParts::RunScale(*m_progress);
}

void CUIContentWnd::Preview(const ContentService::Snapshot& snapshot)
{
    auto model = std::make_unique<ui::ContentFiles>();
    model->Fill(snapshot);
    Follow(*model);
    m_preview = std::move(model);
    m_binder.Show(*m_model);
}

void CUIContentWnd::SendMessage(CUIWindow* window, s16 message, void* data)
{
    CUIWndCallback::OnEvent(window, message, data);
    inherited::SendMessage(window, message, data);
}

bool CUIContentWnd::OnKeyboardAction(int dik, EUIMessages keyboardAction)
{
    // Leaving this window means leaving the game: only its button does that.
    if (keyboardAction == WINDOW_KEY_PRESSED && IsBinded(kQUIT, dik))
    {
        if (m_preview)
            HideDialog();
        return true;
    }
    return inherited::OnKeyboardAction(dik, keyboardAction);
}

CUIWindow* CUIContentWnd::PadEntry() { return m_action && m_action->IsShown() ? m_action : m_exit; }

void CUIContentWnd::OnAction(CUIWindow*, void*)
{
    if (m_preview)
        HideDialog();
    else if (m_model->stage == ui::ContentStage::Ready)
        m_model->restart();
    else
        m_model->repair();
}

void CUIContentWnd::OnExit(CUIWindow*, void*)
{
    if (m_preview)
        HideDialog();
    else
        m_model->quit();
}

void CUIContentWnd::ShowStage(ui::ContentStage stage)
{
    using ui::ContentStage;
    struct Words
    {
        pcstr caption, message;
    };
    // in the order of ContentStage
    static constexpr Words words[]{
        {"st_content_caption", "st_content_message"},
        {"st_content_caption_checking", "st_content_message_checking"},
        {"st_content_caption_repairing", "st_content_message_repairing"},
        {"st_services_content_installing", "st_content_message_repairing"},
        {"st_content_caption_repaired", "st_content_message_repaired"},
        {"st_content_caption_repairing", "st_content_message"},
        {"st_content_caption_recovery", "st_content_message_recovery"},
    };
    ServiceParts::SetWords(m_caption, words[size_t(stage)].caption);
    ServiceParts::SetWords(m_message, words[size_t(stage)].message);

    const bool failed = stage == ContentStage::Failed, loading = stage == ContentStage::Loading;
    m_running = stage == ContentStage::Checking || stage == ContentStage::Installing;
    if (m_progress)
    {
        m_progress->Show(m_running || loading || failed);
        ServiceParts::SetScaleColor(*m_progress, ServiceParts::Color(failed ? "bad" : "accent"));
        if (!m_running)
            m_progress->ForceSetProgressPos(static_cast<float>(m_model->load->percent));
    }
    if (m_progressText)
        m_progressText->Show(loading);
    if (stage == ContentStage::Lost)
        ServiceParts::SetWords(m_error, "st_services_content_lost");

    if (m_action)
        m_action->SetText(StringTable().translate(stage == ContentStage::Ready ? "st_content_restart" :
                failed ? "st_content_retry" : "st_content_repair").c_str());
    ShowLines();
}

void CUIContentWnd::ShowLines()
{
    using ui::ContentStage;
    const ContentStage stage = m_model->stage;
    const bool size = stage == ContentStage::Offer && m_model->missing != 0;
    const bool error = stage == ContentStage::Lost || !m_model->failure->empty();
    const bool words = size || error || (stage == ContentStage::Loading && m_progressText);
    if (m_size)
        m_size->Show(size);
    if (m_error)
        m_error->Show(error);
    // a restart that failed leaves the player to start the game himself
    m_buttons.Show(stage == ContentStage::Offer || stage == ContentStage::Ready || stage == ContentStage::Failed,
        stage != ContentStage::Ready || error);
    if (stage == ContentStage::Installing && m_exit)
        m_exit->Enable(false);
    if (!m_pictureFold)
        return;
    const bool picture = stage == ContentStage::Offer;
    const bool scale = m_progress->IsShown();
    m_picture->Show(picture);
    m_folds.Size(*m_pictureFold, picture ? m_folds.Height(*m_pictureFold) : 0.f);
    m_folds.Size(*m_lineFold, words ? m_folds.Height(*m_lineFold) : 0.f);
    m_folds.Size(*m_scaleFold, scale ? m_folds.Height(*m_scaleFold) : 0.f);
    m_folds.Apply();
}
