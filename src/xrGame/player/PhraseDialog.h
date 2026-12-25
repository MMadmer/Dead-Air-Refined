// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "object/dialog_definitions.h"
#include "xrCore/intrusive_ptr.h"
#include "xrEngine/ObjectRef.h"
#include "base/definitions.h"

class CGameObject;

class CPhraseDialog;
class CPhraseDialogManager;

using DIALOG_SHARED_PTR = intrusive_ptr<CPhraseDialog>;
using PHRASE_VECTOR = xr_vector<const CPhrase*>;

// A dialog as two persons have it: a topic one of them can begin, then the talk itself.
class CPhraseDialog : public intrusive_base
{
public:
    explicit CPhraseDialog(std::shared_ptr<const DialogDefinition> dialog) : m_dialog(std::move(dialog)) {}

    const shared_str& GetDialogID() const { return m_dialog->id; }
    int Priority() const { return m_dialog->priority; }
    shared_str DialogCaption() const;
    // Whether the speaker can begin it now.
    bool Precondition(const CGameObject* speaker, const CGameObject* listener) const;

    void Init(CPhraseDialogManager* first_speaker, CPhraseDialogManager* second_speaker);
    bool IsWeSpeaking(const CPhraseDialogManager* person) const { return person == speaker(); }
    CPhraseDialogManager* OurPartner(const CPhraseDialogManager* person) const { return person == m_first ? m_second : m_first; }

    // What the speaker can say now, the phrases that take the most goodwill first. None once the talk is finished.
    const PHRASE_VECTOR& PhraseList() const { return m_phrases; }
    bool allIsDummy() const;
    bool IsFinished() const { return m_finished; }

    // Null for an id that the dialog does not have.
    const CPhrase* GetPhrase(const shared_str& id) const { return m_dialog->phrases.find(id); }
    shared_str GetPhraseText(const shared_str& id) const;

    // The speaker says the phrase and it is the other's turn, who hears of it. The pointer is the one that holds the
    // talk: it is empty afterwards when what follows from the phrase has ended the talk.
    static void SayPhrase(DIALOG_SHARED_PTR& talk, const shared_str& phrase_id);

private:
    CPhraseDialogManager* speaker() const { return m_first_speaks ? m_first : m_second; }

    std::shared_ptr<const DialogDefinition> m_dialog;
    PHRASE_VECTOR m_phrases;
    ObjectRef<CPhraseDialogManager> m_first;
    ObjectRef<CPhraseDialogManager> m_second;
    bool m_first_speaks{true};
    bool m_finished{};
};
