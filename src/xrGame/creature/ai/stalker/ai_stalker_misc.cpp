////////////////////////////////////////////////////////////////////////////
//	Module 		: ai_stalker_misc.cpp
//	Created 	: 27.02.2003
//  Modified 	: 27.02.2003
//	Author		: Dmitriy Iassenev
//	Description : Miscellaneous functions for monster "Stalker"
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "creature/ai/stalker/ai_stalker_impl.h"
#include "base/ai/stalker/ai_stalker_space.h"
#include "item/Bolt.h"
#include "item/Inventory.h"
#include "object/relation_registry.h"
#include "creature/memory_manager.h"
#include "item/item_manager.h"
#include "item/Explosive.h"
#include "creature/agent_manager.h"
#include "creature/agent_member_manager.h"
#include "creature/agent_explosive_manager.h"
#include "creature/agent_location_manager.h"
#include "creature/danger_object_location.h"
#include "creature/member_order.h"
#include "object/Level.h"
#include "creature/sound_player.h"
#include "creature/enemy_manager.h"
#include "creature/danger_manager.h"
#include "object/visual_memory_manager.h"
#include "creature/agent_enemy_manager.h"
#include "creature/da_ai_comms.h"
#include "creature/da_ai_social.h"
#include "creature/da_ai_tactics.h"
#include "creature/CustomMonster.h"
#include "creature/danger_object.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "item/inventory_item.h"
#include "item/InventoryOwner.h"
#include "base/memory_space.h"
#include "item/Missile.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/ObjectRef.h"
#include "xrEngine/xr_object_list.h"
#include "base/alife_space.h"
#include "creature/stalker_data.h"

namespace
{
// configs\engine\stalker_danger.ltx, milliseconds and metres
struct ReactionData
{
    u32 tolls_after, grenade_after;
    float friendly_grenade_within;
    u32 explosive_for;
    float explosive_around;

    void Read(const Tuning::Section& in)
    {
        in(tolls_after, "tolls_after");
        in(grenade_after, "grenade_after");
        in(friendly_grenade_within, "friendly_grenade_within");
        in(explosive_for, "explosive_for");
        in(explosive_around, "explosive_around");
    }
};
const Tuning::Table<ReactionData> g_reaction{"engine_stalker_reaction"};
} // namespace

bool CAI_Stalker::useful(const CItemManager* manager, const CGameObject* object) const
{
    const CExplosive* explosive = smart_cast<const CExplosive*>(object);

    // Only the member who sees the explosive keeps its covers away from it (H12).
    if (explosive && smart_cast<const CInventoryItem*>(object))
        agent_manager().location().add(xr_new<CDangerObjectLocation>(object, Device.dwTimeGlobal,
            g_reaction->explosive_for, g_reaction->explosive_around,
            DaAi::Tactics::grenade_danger_own_only() ? agent_manager().member().mask(this) :
                                                       MemorySpace::squad_mask_type(-1)));

    if (explosive && (explosive->CurrentParentID() != 0xffff))
    {
        agent_manager().explosive().register_explosive(explosive, object);
        CEntityAlive* entity_alive = smart_cast<CEntityAlive*>(Level().Objects.net_Find(explosive->CurrentParentID()));
        if (entity_alive)
            memory().danger().add(CDangerObject(entity_alive, object->Position(), Device.dwTimeGlobal,
                CDangerObject::eDangerTypeGrenade, CDangerObject::eDangerPerceiveTypeVisual, object));
    }

    if (!memory().item().useful(object))
        return (false);

    const CInventoryItem* inventory_item = smart_cast<const CInventoryItem*>(object);
    if (!inventory_item || !inventory_item->useful_for_NPC())
        return (false);

    const CBolt* bolt = smart_cast<const CBolt*>(object);
    if (bolt)
        return (false);

    CInventory* inventory_non_const = const_cast<CInventory*>(&inventory());
    CInventoryItem* inventory_item_non_const = const_cast<CInventoryItem*>(inventory_item);
    if (!inventory_non_const->CanTakeItem(inventory_item_non_const))
        return (false);

    return (true);
}

float CAI_Stalker::evaluate(const CItemManager* manager, const CGameObject* object) const
{
    float distance = Position().distance_to_sqr(object->Position());
    distance = !fis_zero(distance) ? distance : EPS_L;
    return (distance);
}

bool CAI_Stalker::useful(const CEnemyManager* manager, const CEntityAlive* object) const
{
    if (!agent_manager().enemy().useful_enemy(object, this))
        return (false);

    return (memory().enemy().useful(object));
}

ALife::ERelationType CAI_Stalker::tfGetRelationType(const CEntityAlive* tpEntityAlive) const
{
    if (tpEntityAlive && DaAi::Social::fights(*this, *tpEntityAlive))
        return ALife::eRelationTypeEnemy;

    const CInventoryOwner* pOtherIO = smart_cast<const CInventoryOwner*>(tpEntityAlive);

    ALife::ERelationType relation = ALife::eRelationTypeDummy;

    if (pOtherIO && !(const_cast<CEntityAlive*>(tpEntityAlive)->cast_base_monster()))
        relation = RELATION_REGISTRY().GetRelationType(static_cast<const CInventoryOwner*>(this), pOtherIO);

    if (ALife::eRelationTypeDummy != relation)
        return relation;
    else
        return inherited::tfGetRelationType(tpEntityAlive);
}

void CAI_Stalker::react_on_grenades()
{
    CMemberOrder::CGrenadeReaction& reaction = agent_manager().member().member(this).grenade_reaction();
    if (!reaction.m_processing || reaction.lost())
        return;

    if (Device.dwTimeGlobal < reaction.m_time + g_reaction->grenade_after)
        return;

    const CMissile* missile = smart_cast<const CMissile*>(reaction.m_grenade.get());

    if (missile && agent_manager().member().group_behaviour())
    {
        CEntityAlive* initiator =
            smart_cast<CEntityAlive*>(Level().Objects.net_Find(reaction.m_grenade->CurrentParentID()));
        if (initiator)
        {
            // With comms the warning is a message: it reaches mates by the physical channels, with latency.
            using namespace DaAi::Comms;
            const u16 grenade = reaction.m_game_object ? reaction.m_game_object->ID() : u16(-1);
            if (is_relation_enemy(initiator))
            {
                if (!request(*this, Kind::grenade, grenade, 0, urgent, StalkerSpace::eStalkerSoundGrenadeAlarm))
                    sound().play(StalkerSpace::eStalkerSoundGrenadeAlarm);
            }
            else if (missile->Position().distance_to(Position()) < g_reaction->friendly_grenade_within)
            {
                if (!request(*this, Kind::grenade, grenade, 1, urgent, StalkerSpace::eStalkerSoundFriendlyGrenadeAlarm))
                {
                    u32 const time = missile->destroy_time() >= Device.dwTimeGlobal ?
                        u32(missile->destroy_time() - Device.dwTimeGlobal) :
                        0;
                    const auto& before = g_stalker_pauses->before_friendly_grenade;
                    sound().play(
                        StalkerSpace::eStalkerSoundFriendlyGrenadeAlarm, time + before.most, time + before.least);
                }
            }
        }
    }

    reaction.clear();
}

void CAI_Stalker::react_on_member_death()
{
    CMemberOrder::CMemberDeathReaction& reaction = agent_manager().member().member(this).member_death_reaction();
    if (!reaction.m_processing || reaction.lost())
        return;

    if (Device.dwTimeGlobal < reaction.m_time + g_reaction->tolls_after)
        return;

    if (agent_manager().member().group_behaviour())
    {
        using namespace DaAi::Comms;
        const u16 member = reaction.m_member->ID();
        if (!reaction.m_member->g_Alive())
        {
            if (!request(*this, Kind::man_down, member))
                sound().play(StalkerSpace::eStalkerSoundTolls, g_stalker_pauses->before_tolls.most,
                    g_stalker_pauses->before_tolls.least);
        }
        else if (!request(*this, Kind::man_down, member, 1, 0, StalkerSpace::eStalkerSoundWounded))
            sound().play(StalkerSpace::eStalkerSoundWounded, g_stalker_pauses->before_wounded.most,
                g_stalker_pauses->before_wounded.least);
    }

    reaction.clear();
}

void CAI_Stalker::process_enemies()
{
    if (memory().enemy().selected())
        return;

    using squad_mask_type = MemorySpace::squad_mask_type;
    using VISIBLES = CVisualMemoryManager::VISIBLES;

    squad_mask_type mask = memory().visual().mask();
    VISIBLES::const_iterator I = memory().visual().objects().begin();
    VISIBLES::const_iterator E = memory().visual().objects().end();
    for (; I != E; ++I)
    {
        if (!(*I).visible(mask))
            continue;

        const CAI_Stalker* member = smart_cast<const CAI_Stalker*>((*I).m_object.get());
        if (!member)
            continue;

        if (is_relation_enemy(member))
            continue;

        if (!member->g_Alive())
            continue;

        // With comms a busy friend in own sight is a witness cue: where he looks, never his enemy or his danger (C28).
        if (DaAi::Comms::witness(*this, *member))
            continue;

        if (!member->memory().enemy().selected())
        {
            if (!memory().danger().selected() && member->memory().danger().selected())
                memory().danger().add(*member->memory().danger().selected());
            continue;
        }

        //Alundaio: Only transfer enemy if I can see member at this very moment!
        if (!memory().visual().visible_now(member))
            continue;
        //Alundaio: END

        memory().make_object_visible_somewhen(member->memory().enemy().selected());
        break;
    }
}
