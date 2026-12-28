// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrInterface/Model/Services.h"
#include "xrInterface/Stage/UIDialogWnd.h"
#include "xrInterface/Views/Services/ServiceParts.h"
#include "xrUICore/Callbacks/UIWndCallback.h"
#include "xrUICore/UIMessages.h"

// A release of the installed line: what it brings, its download and the restart that installs it.
class CUIUpdateWnd final : public CUIDialogWnd, public CUIWndCallback
{
    using inherited = CUIDialogWnd;

public:
    CUIUpdateWnd();

    bool Init();
    void Show(bool status) override;
    void Update() override;
    void SendMessage(CUIWindow* window, s16 message, void* data) override;
    bool OnKeyboardAction(int dik, EUIMessages keyboardAction) override;
    CUIWindow* PadEntry() override;
    pcstr BackWords() const override { return CanDismiss() ? inherited::BackWords() : nullptr; }
    pcstr GetDebugType() override { return "CUIUpdateWnd"; }
    // The window over a made-up release instead of the update service's own (dar_ui_dialog): for
    // working on its layout. Its buttons only close it.
    void Preview(const UpdateService::Snapshot& snapshot);

private:
    void Follow(ui::Release& model);
    void OnAction(CUIWindow*, void*);
    void OnCancel(CUIWindow*, void*);
    void ShowStage(ui::UpdateStage stage);
    void ShowVersion(const xr_string& version);
    void ShowLoad(const ui::DownloadView& load);
    [[nodiscard]] bool CanDismiss() const { return m_model->stage != ui::UpdateStage::Loading; }

    CUIStatic* m_caption{};
    CUIStatic* m_installed{};
    CUIStatic* m_version{};
    CUIStatic* m_message{};
    CUIStatic* m_size{};
    CUIStatic* m_theme{};
    CUIStatic* m_progressText{};
    CUIStatic* m_error{};
    CUIProgressBar* m_progress{};
    CUIButton* m_action{};
    CUIButton* m_cancel{};
    CUIButton* m_close{};
    ServiceParts::ChangeList m_changes;
    // The line of a failure stands over the list and moves it down.
    float m_themeTop{}, m_listTop{}, m_listBottom{};

    std::unique_ptr<ui::Release> m_preview;
    ui::Release* m_model{};
    ui::Binder m_binder;
};
