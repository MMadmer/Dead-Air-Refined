// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Services/UIMajorUpdateWnd.h"

#include "xrCore/ProductVersion.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrServices/UpdateService.h"
#include "xrUICore/Buttons/UIButton.h"
#include "xrUICore/Buttons/UICheckButton.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/XML/xrUIXmlParser.h"

CUIMajorUpdateWnd::CUIMajorUpdateWnd() : CUIDialogWnd(CUIMajorUpdateWnd::GetDebugType())
{
    m_bWorkInPause = true;
    StayAwake(true);
}

bool CUIMajorUpdateWnd::Init()
{
    CUIXml xml;
    if (!xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "ui_update_major.xml", false))
        return false;

    CUIXmlInit::InitWindow(xml, "main", 0, this);
    UIHelper::CreateStatic(xml, "main:background", this, false);
    UIHelper::CreateStatic(xml, "main:caption", this, false);
    m_installed = UIHelper::CreateStatic(xml, "main:installed", this, false);
    m_version = UIHelper::CreateStatic(xml, "main:version", this, false);
    m_message = UIHelper::CreateStatic(xml, "main:message", this, false);
    m_warning = UIHelper::CreateStatic(xml, "main:warning", this, false);
    UIHelper::CreateStatic(xml, "main:folder_hint", this, false);
    m_theme = UIHelper::CreateStatic(xml, "main:theme", this, false);
    m_changes.Init(xml, this);
    m_quiet = UIHelper::CreateCheck(xml, "main:disable_checks", this, false);
    UIHelper::CreateStatic(xml, "main:disable_checks_label", this, false);
    m_action = ServiceParts::CreateButton(xml, "main:action", this);
    m_cancel = ServiceParts::CreateButton(xml, "main:cancel", this);

    if (m_installed)
        m_installed->SetText(DeadAirRefined::Version);
    if (m_warning)
        m_warning->SetText(StringTable().Format("st_services_major_warning", DeadAirRefined::Version).c_str());

    if (m_action)
    {
        Register(m_action);
        AddCallback(m_action, BUTTON_CLICKED, MakeDelegate<&CUIMajorUpdateWnd::OnOpenPage>(this));
    }
    if (m_cancel)
    {
        Register(m_cancel);
        AddCallback(m_cancel, BUTTON_CLICKED, MakeDelegate<&CUIMajorUpdateWnd::OnClose>(this));
    }
    if (m_quiet)
    {
        Register(m_quiet);
        AddCallback(m_quiet, BUTTON_CLICKED, MakeDelegate<&CUIMajorUpdateWnd::OnNotice>(this));
    }
    Follow(ui::major_release());
    return true;
}

void CUIMajorUpdateWnd::Follow(ui::MajorRelease& model)
{
    m_model = &model;
    m_binder.Clear();
    m_binder.Bind(model.version, [this](const xr_string& version)
    {
        if (m_version)
            m_version->SetText(version.c_str());
        if (m_message)
            m_message->SetText(StringTable().Format("st_update_major_message", DeadAirRefined::Version,
                version.c_str()).c_str());
    });
    m_binder.Bind(model.theme, [this](const xr_string& theme)
    {
        if (!m_theme)
            return;
        m_theme->SetText(theme.c_str());
        m_theme->Show(!theme.empty());
    });
    m_binder.Bind(model.changes, [this](const xr_string& changes) { m_changes.Set(changes); });
    m_binder.Bind(model.notice, [this](bool notice)
    {
        if (m_quiet)
            m_quiet->SetCheck(!notice);
    });
}

void CUIMajorUpdateWnd::Show(bool status)
{
    inherited::Show(status);
    if (status)
        m_binder.Show(*m_model);
    else if (m_preview)
    {
        Follow(ui::major_release());
        m_preview.reset();
    }
}

void CUIMajorUpdateWnd::Update()
{
    inherited::Update();
    m_binder.Show(*m_model);
}

void CUIMajorUpdateWnd::Preview(const UpdateService::Snapshot& snapshot)
{
    auto model = std::make_unique<ui::MajorRelease>();
    model->Fill(snapshot);
    Follow(*model);
    m_preview = std::move(model);
    m_binder.Show(*m_model);
}

void CUIMajorUpdateWnd::SendMessage(CUIWindow* window, s16 message, void* data)
{
    CUIWndCallback::OnEvent(window, message, data);
    inherited::SendMessage(window, message, data);
}

bool CUIMajorUpdateWnd::OnKeyboardAction(int dik, EUIMessages keyboardAction)
{
    if (keyboardAction == WINDOW_KEY_PRESSED && IsBinded(kQUIT, dik))
    {
        OnClose(nullptr, nullptr);
        return true;
    }
    return inherited::OnKeyboardAction(dik, keyboardAction);
}

CUIWindow* CUIMajorUpdateWnd::PadEntry() { return m_action; }

void CUIMajorUpdateWnd::OnOpenPage(CUIWindow*, void*) { m_model->open(); }

void CUIMajorUpdateWnd::OnClose(CUIWindow*, void*)
{
    m_model->dismiss();
    HideDialog();
}

void CUIMajorUpdateWnd::OnNotice(CUIWindow*, void*) { m_model->notify(!m_quiet->GetCheck()); }
