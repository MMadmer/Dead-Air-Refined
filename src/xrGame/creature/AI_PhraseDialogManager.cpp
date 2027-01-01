// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "creature/AI_PhraseDialogManager.h"

#include "item/InventoryOwner.h"
#include "object/relation_registry.h"
#include "object/dialog_definitions.h"
#include "object/Screen.h"
#include "base/character_info_defs.h"
#include "xrCore/Tuning.h"

namespace
{
struct NpcTalk
{
    shared_str everybody_offers;
    void Read(const Tuning::Section& in) { in(everybody_offers, "everybody_offers"); }
};
const Tuning::Table<NpcTalk> g_npc_talk{"engine_npc_talk"};
} // namespace

void CAI_PhraseDialogManager::ReceivePhrase(DIALOG_SHARED_PTR& dialog)
{
    const PHRASE_VECTOR& phrases = dialog->PhraseList();
    if (phrases.empty())
        return;

    const CInventoryOwner* const we = smart_cast<const CInventoryOwner*>(this);
    const CInventoryOwner* const partner = smart_cast<const CInventoryOwner*>(dialog->OurPartner(this));

    // The warmest phrase his attitude allows, else the rudest there is; by chance one of those that take as much.
    const CHARACTER_GOODWILL attitude = RELATION_REGISTRY::GetAttitude(partner, we);
    const auto allowed = std::ranges::find_if(phrases, [attitude](const CPhrase* phrase) { return attitude >= phrase->goodwill; });
    const int goodwill = (allowed == phrases.end() ? phrases.back() : *allowed)->goodwill;
    PHRASE_VECTOR alike;
    std::ranges::copy_if(
        phrases, std::back_inserter(alike), [goodwill](const CPhrase* phrase) { return phrase->goodwill == goodwill; });
    const CPhrase* const answer = ::Random.pick(alike);

    screen::hear_answer(dialog->GetPhraseText(answer->id), we->Name());
    SayPhrase(dialog, answer->id);
}

void CAI_PhraseDialogManager::UpdateAvailableDialogs(CPhraseDialogManager* partner)
{
    m_AvailableDialogs.clear();
    m_CheckedDialogs.clear();

    if (m_start_dialog.size())
        AddAvailableDialog(m_start_dialog, partner);
    AddAvailableDialog(g_npc_talk->everybody_offers, partner);

    CPhraseDialogManager::UpdateAvailableDialogs(partner);
}
