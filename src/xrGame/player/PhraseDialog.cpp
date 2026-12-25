// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "player/PhraseDialog.h"
#include "player/PhraseDialogManager.h"

#include "player/Actor.h"
#include "object/GameObject.h"
#include "alife/PhraseScript.h"

shared_str CPhraseDialog::DialogCaption() const { return m_dialog->caption.size() ? m_dialog->caption : GetPhraseText("0"); }

bool CPhraseDialog::Precondition(const CGameObject* speaker, const CGameObject* listener) const
{
    return m_dialog->script.Precondition(speaker, listener, m_dialog->id.c_str(), "", "");
}

void CPhraseDialog::Init(CPhraseDialogManager* first_speaker, CPhraseDialogManager* second_speaker)
{
    m_first = {first_speaker, smart_cast<const CGameObject*>(first_speaker)};
    m_second = {second_speaker, smart_cast<const CGameObject*>(second_speaker)};
    m_first_speaks = true;
    m_finished = false;
    m_phrases.assign(1, GetPhrase("0"));
}

bool CPhraseDialog::allIsDummy() const { return std::ranges::all_of(m_phrases, &CPhrase::IsDummy); }

shared_str CPhraseDialog::GetPhraseText(const shared_str& id) const
{
    const CPhrase* const phrase = GetPhrase(id);
    if (!phrase)
        return {};

    // The caption of a topic is asked for before there are speakers.
    const CGameObject* const first = smart_cast<const CGameObject*>(m_first.get());
    const CGameObject* const second = smart_cast<const CGameObject*>(m_second.get());
    if (!phrase->script_text.size())
        return phrase->script.GetScriptText(phrase->text, first, second, m_dialog->id.c_str(), id.c_str());

    const CGameObject* const person = smart_cast<const CActor*>(first) ? second : first;
    return phrase_script_text(phrase->script_text, phrase->text, person, m_dialog->id.c_str(), id.c_str());
}

void CPhraseDialog::SayPhrase(DIALOG_SHARED_PTR& talk, const shared_str& phrase_id)
{
    const DIALOG_SHARED_PTR dialog = talk;
    CPhraseDialogManager* const speaker = dialog->speaker();
    CPhraseDialogManager* const listener = dialog->OurPartner(speaker);
    const CGameObject* const speaking = smart_cast<const CGameObject*>(speaker);
    const CGameObject* const listening = smart_cast<const CGameObject*>(listener);
    const pcstr id = dialog->GetDialogID().c_str();

    const CPhrase* const said = dialog->GetPhrase(phrase_id);
    dialog->m_first_speaks = !dialog->m_first_speaks;
    if (said)
    {
        said->script.Action(speaking, listening, id, said->id.c_str());
        if (talk != dialog)
            return;
    }

    dialog->m_phrases.clear();
    if (said)
    {
        for (const CPhrase* next : said->next)
        {
            if (next->script.Precondition(listening, speaking, id, said->id.c_str(), next->id.c_str()))
                dialog->m_phrases.push_back(next);
        }
        std::ranges::stable_sort(dialog->m_phrases, std::ranges::greater(), &CPhrase::goodwill);
    }
    dialog->m_finished = dialog->m_phrases.empty();
    if (dialog->m_finished && (!said || !said->next.empty()))
        Msg("! No available phrase to say, dialog[%s] ends after the phrase [%s]", id, phrase_id.c_str());

    if (listener)
        listener->ReceivePhrase(talk);
}
