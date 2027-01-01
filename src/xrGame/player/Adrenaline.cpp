// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "player/Adrenaline.h"

#include "player/Actor.h"
#include "object/Level.h"
#include "base/ai_space.h"
#include "alife/alife_object_registry.h"
#include "alife/alife_simulator.h"
#include "xrCommon/xr_hash_map.h"
#include "xrCore/Tuning.h"

#include <cmath>
#include "alife/alife_simulator_base.h"
#include "object/GameObject.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"
#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects_ALife.h"

namespace
{
// configs\engine\player_condition.ltx
struct PlayerAdrenalineData
{
    float wider_view;

    void Read(const Tuning::Section& in) { in(wider_view, "wider_view"); }
};
const Tuning::Table<PlayerAdrenalineData> g_player_adrenaline{"engine_player_adrenaline"};

xr_flat_hash_map<u16, SActorAdrenalineSaveState> staged_adrenaline;

u32 checksum_of(pcstr section) { return crc32(section, u32(xr_strlen(section))); }

bool still_runs(const float seconds) { return std::isfinite(seconds) && seconds > 0.f; }
} // namespace

float Adrenaline::view_scale() const { return 1.f + g_player_adrenaline->wider_view * m_left; }

void Adrenaline::set(const float seconds)
{
    R_ASSERT2(std::isfinite(seconds), "Actor adrenaline time must be finite");
    m_left = std::max(seconds, 0.f);
}

void Adrenaline::take_from_save(const CActor& actor, const u16 object)
{
    m_left = 0.f;
    const auto staged = staged_adrenaline.find(object);
    if (staged == staged_adrenaline.end())
        return;
    if (staged->second.sectionChecksum == checksum_of(actor.cNameSect().c_str()))
        m_left = staged->second.remaining;
    staged_adrenaline.erase(staged);
}

xr_vector<SActorAdrenalineSaveState> Adrenaline::records()
{
    xr_vector<SActorAdrenalineSaveState> result;
    if (!ai().get_alife())
        return result;

    u32 next = 0;
    while (const CSE_ALifeDynamicObject* const server =
               ai().alife().objects().next_save_extension_object(ESaveExtensionObjectType::Actor, next))
    {
        if (server->ID == u16(-1))
            continue;
        const u32 checksum = checksum_of(server->s_name.c_str());
        const auto* const actor = g_pGameLevel ? smart_cast<CActor*>(Level().Objects.net_Find(server->ID)) : nullptr;
        if (actor && still_runs(actor->adrenaline().left()) && checksum_of(actor->cNameSect().c_str()) == checksum)
        {
            result.push_back({checksum, actor->adrenaline().left(), server->ID});
            continue;
        }
        const auto staged = staged_adrenaline.find(server->ID);
        if (staged == staged_adrenaline.end())
            continue;
        if (staged->second.sectionChecksum == checksum)
            result.push_back(staged->second);
        else
            staged_adrenaline.erase(staged);
    }
    return result;
}

void Adrenaline::stage(const xr_vector<SActorAdrenalineSaveState>& records)
{
    staged_adrenaline.clear();
    for (const SActorAdrenalineSaveState& record : records)
        if (record.objectId != u16(-1) && still_runs(record.remaining))
            staged_adrenaline.insert_or_assign(record.objectId, record);
}

void Adrenaline::forget_staged() { staged_adrenaline.clear(); }
void Adrenaline::forget_staged(const CSE_Abstract& object) { staged_adrenaline.erase(object.ID); }
