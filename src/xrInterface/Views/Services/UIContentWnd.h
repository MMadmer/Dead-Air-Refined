// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrInterface/Model/Services.h"
#include "xrInterface/Stage/UIDialogWnd.h"
#include "xrInterface/Views/Services/ServiceParts.h"
#include "xrUICore/Callbacks/UIWndCallback.h"
#include "xrUICore/UIMessages.h"

// Shown when the installation is missing content it declares.
//
// Two ways out: download what is missing, or quit. There is no "play anyway" - with content
// unmounted a level load is a missing-asset crash, so offering it would only trade a clear
// message for an unexplained one. The window says what to do and how much it costs; which
// bundle is missing and why goes to the log and the diagnostic report, where it helps.
//
// A completed download ends in a relaunch rather than resuming play: the filesystem indexes its
// archives once, at startup, so bundles that arrive during a session are not usable in it.
class CUIContentWnd final : public CUIDialogWnd, public CUIWndCallback
{
    using inherited = CUIDialogWnd;

public:
    CUIContentWnd();

    bool Init();
    void Show(bool status) override;
    void Update() override;
    void SendMessage(CUIWindow* window, s16 message, void* data) override;
    bool OnKeyboardAction(int dik, EUIMessages keyboardAction) override;
    CUIWindow* PadEntry() override;
    pcstr BackWords() const override { return m_preview ? inherited::BackWords() : nullptr; }
    // The window over a made-up repair instead of the content service's (dar_ui_dialog): for its
    // layout. Its buttons only close it.
    void Preview(const ContentService::Snapshot& snapshot);

    pcstr GetDebugType() override { return "CUIContentWnd"; }

private:
    void Follow(ui::ContentFiles& model);
    void ShowStage(ui::ContentStage stage);
    void ShowLines();
    void OnAction(CUIWindow*, void*);
    void OnExit(CUIWindow*, void*);

    CUIStatic* m_caption{};
    CUIWindow* m_picture{};
    CUIStatic* m_message{};
    CUIStatic* m_size{};
    CUIStatic* m_progressText{};
    CUIStatic* m_error{};
    CUIProgressBar* m_progress{};
    CUIButton* m_action{};
    CUIButton* m_exit{};
    ServiceParts::ButtonPair m_buttons;
    ServiceParts::Folds m_folds;
    std::optional<size_t> m_pictureFold, m_lineFold, m_scaleFold;
    bool m_running{}; // nobody knows how long it takes

    std::unique_ptr<ui::ContentFiles> m_preview;
    ui::ContentFiles* m_model{};
    ui::Binder m_binder;
};
