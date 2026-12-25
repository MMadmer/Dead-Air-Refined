// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "interface/ui/UIDialogWnd.h"
#include "xrServices/UpdateService.h"
#include "xrUICore/Callbacks/UIWndCallback.h"
#include "xrUICore/UIMessages.h"

class CUIWindow;

class CUI3tButton;
class CUIProgressBar;
class CUIScrollView;
class CUIStatic;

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
    pcstr GetDebugType() override { return "CUIUpdateWnd"; }
    // The window over a made-up release instead of the update service's own (dar_ui_dialog): for
    // working on its layout. Its buttons only close it.
    void Preview(const UpdateService::Snapshot& snapshot);

private:
    void OnAction(CUIWindow*, void*);
    void OnCancel(CUIWindow*, void*);
    void Refresh(const UpdateService::Snapshot& snapshot);
    bool CanDismiss(UpdateService::State state) const;

    CUIStatic* m_caption{};
    // Optional release headline above the change list; hidden when the notes carry none.
    CUIStatic* m_theme{};
    CUIStatic* m_message{};
    CUIStatic* m_size{};
    CUIScrollView* m_changes{};
    CUIStatic* m_changesText{};
    CUIStatic* m_progressText{};
    CUIStatic* m_error{};
    CUIProgressBar* m_progress{};
    CUI3tButton* m_action{};
    CUI3tButton* m_cancel{};
    float m_actionTwoButtonX{};
    UpdateService::State m_lastState{UpdateService::State::Idle};
    std::shared_ptr<const UpdateService::Texts> m_lastTexts;
    u64 m_lastTotal{~0ull};
    std::optional<UpdateService::Snapshot> m_preview;

    UpdateService::Snapshot Current() const { return m_preview ? *m_preview : UpdateService::GetSnapshot(); }
};
