// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "player/PhraseDialogManager.h"
#include "player/PhraseDialog.h"

// A person who answers the actor by himself.
class CAI_PhraseDialogManager : public CPhraseDialogManager
{
public:
    void ReceivePhrase(DIALOG_SHARED_PTR& dialog) override;
    void UpdateAvailableDialogs(CPhraseDialogManager* partner) override;

    // What he begins with when the actor comes to talk.
    const shared_str& GetStartDialog() const { return m_start_dialog; }
    void SetStartDialog(const shared_str& dialog_id) { m_start_dialog = dialog_id; }
    void SetDefaultStartDialog(const shared_str& dialog_id) { m_default_start_dialog = dialog_id; }
    void SetFirstDialog(const shared_str& dialog_id)
    {
        if (!m_start_dialog.size())
            m_start_dialog = m_default_start_dialog = dialog_id;
    }
    void RestoreDefaultStartDialog() { m_start_dialog = m_default_start_dialog; }

private:
    shared_str m_start_dialog;
    shared_str m_default_start_dialog;
};
