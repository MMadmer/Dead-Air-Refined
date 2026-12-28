// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrInterface/Model/Services.h"
#include "xrInterface/Stage/UIDialogWnd.h"
#include "xrInterface/Views/Services/ServiceParts.h"
#include "xrUICore/Callbacks/UIWndCallback.h"
#include "xrUICore/UIMessages.h"

class CUICheckButton;

// Announces a release of a higher major version.
//
// Such a release is never downloaded from here: it installs into its own folder and is not
// compatible with this installation's saves and mods, so the only action offered is opening its
// page in the browser. The window appears on every start until the player updates or turns the
// notice off; closing it silences the notice for this session only.
class CUIMajorUpdateWnd final : public CUIDialogWnd, public CUIWndCallback
{
    using inherited = CUIDialogWnd;

public:
    CUIMajorUpdateWnd();

    bool Init();
    void Show(bool status) override;
    void Update() override;
    void SendMessage(CUIWindow* window, s16 message, void* data) override;
    bool OnKeyboardAction(int dik, EUIMessages keyboardAction) override;
    CUIWindow* PadEntry() override;
    pcstr GetDebugType() override { return "CUIMajorUpdateWnd"; }
    // The window over a made-up release (dar_ui_dialog): for working on its layout.
    void Preview(const UpdateService::Snapshot& snapshot);

private:
    void Follow(ui::MajorRelease& model);
    void OnOpenPage(CUIWindow*, void*);
    void OnClose(CUIWindow*, void*);
    void OnNotice(CUIWindow*, void*);

    CUIStatic* m_installed{};
    CUIStatic* m_version{};
    CUIStatic* m_message{};
    CUIStatic* m_warning{};
    CUIStatic* m_theme{};
    CUICheckButton* m_quiet{};
    CUIButton* m_action{};
    CUIButton* m_cancel{};
    ServiceParts::ChangeList m_changes;

    std::unique_ptr<ui::MajorRelease> m_preview;
    ui::MajorRelease* m_model{};
    ui::Binder m_binder;
};
