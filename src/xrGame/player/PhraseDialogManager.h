// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "player/PhraseDialog.h"

// A person who can talk.
class CPhraseDialogManager
{
public:
    using DIALOG_VECTOR = xr_vector<DIALOG_SHARED_PTR>;

    CPhraseDialogManager();
    virtual ~CPhraseDialogManager();

    // Lists the dialogs that can be begun with the partner now.
    virtual void UpdateAvailableDialogs(CPhraseDialogManager* partner);
    const DIALOG_VECTOR& AvailableDialogs() const { return m_AvailableDialogs; }
    // Null when the dialog is not among them.
    DIALOG_SHARED_PTR GetDialogByID(const shared_str& dialog_id) const;

    // This person begins the dialog.
    void InitDialog(CPhraseDialogManager* partner, DIALOG_SHARED_PTR& dialog) { dialog->Init(this, partner); }
    void SayPhrase(DIALOG_SHARED_PTR& dialog, const shared_str& phrase_id);
    // The other has said something, or has ended the talk with it.
    virtual void ReceivePhrase(DIALOG_SHARED_PTR& dialog) {}

protected:
    void AddAvailableDialog(const shared_str& dialog_id, CPhraseDialogManager* partner);

    DIALOG_VECTOR m_AvailableDialogs;
    xr_vector<shared_str> m_CheckedDialogs; // the available ones and those that cannot be begun
};
