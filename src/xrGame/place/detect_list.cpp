// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "item/detect_list.h"
#include "xrSound/SoundTypes.h"
#include "item/Artefact.h"
#include "place/CustomZone.h"

DetectListBase::~DetectListBase()
{
    for (auto& [section, kind] : m_kinds)
        HUD_SOUND_ITEM::DestroySound(kind.sound);
}

void DetectListBase::load(const pcstr section, const pcstr prefix)
{
    string256 key;
    for (u32 number = 1;; ++number)
    {
        xr_sprintf(key, "%s_class_%u", prefix, number);
        if (!pSettings->line_exist(section, key))
            return;
        Kind& kind = m_kinds[pSettings->r_string(section, key)];

        xr_sprintf(key, "%s_freq_%u", prefix, number);
        kind.periods = pSettings->r_fvector2(section, key);

        xr_sprintf(key, "%s_sound_%u_", prefix, number);
        HUD_SOUND_ITEM::LoadSound(section, key, kind.sound, SOUND_TYPE_ITEM);
    }
}

DetectListBase::Kind* DetectListBase::kind_of(const IGameObject& object)
{
    const auto found = m_kinds.find(object.cNameSect());
    return found != m_kinds.end() ? &found->second : nullptr;
}

bool ArtefactsInReach::feel_touch_contact(IGameObject* object)
{
    const CArtefact* const artefact = kind_of(*object) ? smart_cast<CArtefact*>(object) : nullptr;
    return artefact && artefact->GetAfRank() <= m_rank;
}

bool ZonesInReach::feel_touch_contact(IGameObject* object)
{
    const CCustomZone* const zone = kind_of(*object) ? smart_cast<CCustomZone*>(object) : nullptr;
    return zone && zone->IsEnabled();
}
