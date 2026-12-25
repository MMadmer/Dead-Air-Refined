// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "player/PhraseDialogManager.h"

#include "object/GameObject.h"
#include "object/dialog_definitions.h"

CPhraseDialogManager::CPhraseDialogManager() = default;
CPhraseDialogManager::~CPhraseDialogManager() = default;

DIALOG_SHARED_PTR CPhraseDialogManager::GetDialogByID(const shared_str& dialog_id) const
{
    const auto it = std::ranges::find(m_AvailableDialogs, dialog_id,
        [](const DIALOG_SHARED_PTR& dialog) -> const shared_str& { return dialog->GetDialogID(); });
    return it == m_AvailableDialogs.end() ? DIALOG_SHARED_PTR() : *it;
}

void CPhraseDialogManager::SayPhrase(DIALOG_SHARED_PTR& dialog, const shared_str& phrase_id)
{
    VERIFY(dialog->IsWeSpeaking(this));
    CPhraseDialog::SayPhrase(dialog, phrase_id);
}

void CPhraseDialogManager::UpdateAvailableDialogs(CPhraseDialogManager*)
{
    std::ranges::stable_sort(m_AvailableDialogs, std::ranges::greater(),
        [](const DIALOG_SHARED_PTR& dialog) { return dialog->Priority(); });
}

void CPhraseDialogManager::AddAvailableDialog(const shared_str& dialog_id, CPhraseDialogManager* partner)
{
    if (std::ranges::find(m_CheckedDialogs, dialog_id) != m_CheckedDialogs.end())
        return;
    m_CheckedDialogs.push_back(dialog_id);

    std::shared_ptr<const DialogDefinition> definition = find_dialog(dialog_id);
    if (!definition)
    {
        Msg("! There is no dialog [%s]", dialog_id.c_str());
        return;
    }
    DIALOG_SHARED_PTR dialog(xr_new<CPhraseDialog>(std::move(definition)));
    if (dialog->Precondition(smart_cast<const CGameObject*>(this), smart_cast<const CGameObject*>(partner)))
        m_AvailableDialogs.push_back(dialog);
}
