////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_switch_manager.cpp
//	Created 	: 25.12.2002
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife Simulator switch manager
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "alife/alife_switch_manager.h"
#include "alife/ai_trace.h"
#include "alife/xrServer_Objects_ALife.h"
#include "alife/alife_graph_registry.h"
#include "alife/alife_level_registry.h"
#include "alife/alife_object_registry.h"
#include "alife/held_things.h"
#include "alife/IPlayedLevel.h"
#include "xrAICore/Navigation/game_level_cross_table.h"
#include "alife/xrServer.h"
#include "base/ai_space.h"
#include "xrAICore/Navigation/level_graph.h"
#include "base/ai_debug.h"
#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects_ALife_Items.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"

#include <utility>

using namespace ALife;

CALifeSwitchManager::~CALifeSwitchManager() {}
void CALifeSwitchManager::add_online(CSE_ALifeDynamicObject* object, bool update_registries)
{
    VERIFY((ai().game_graph().vertex(object->m_tGraphID)->level_id() == graph().level().level_id()));

    object->m_bOnline = true;
    server().BringOnline(*object);
    for (const auto& [thing, holder] : things_of(objects(), *object))
    {
        // What is carried is where the one who has it stands.
        thing->o_Position = object->o_Position;
        thing->m_tNodeID = object->m_tNodeID;
        thing->m_bOnline = true;
        server().BringOnline(*thing);
    }

    if (psAI_Flags.test(aiALife))
        Msg("[LSS] Spawning object [%s][%s][%d]", object->name_replace(), object->s_name.c_str(), object->ID);

    object->add_online(update_registries);
}

void CALifeSwitchManager::remove_online(CSE_ALifeDynamicObject* object, bool update_registries)
{
    object->m_bOnline = false;

    // The server takes the holder and everything he has apart as they leave the level: each is given back what it held.
    const xr_vector<HeldThing> things = things_of(objects(), *object);
    if (IPlayedLevel* const level = played_level())
    {
        const auto tell = [level](const CSE_ALifeDynamicObject& thing)
        {
            if (smart_cast<const CSE_ALifeItem*>(&thing))
                level->TellItem(thing.ID);
        };
        tell(*object);
        for (const auto& [thing, holder] : things)
            tell(*thing);
    }
    server().Destroy(*object, false);
    VERIFY(object->children.empty());
    object->ID = server().PerformIDgen(object->ID);

    OBJECT_VECTOR unsaved;
    for (const auto& [thing, holder] : things)
    {
        // The identifier of one that never came to the level is still its own.
        if (std::exchange(thing->m_bOnline, false))
            thing->ID = server().PerformIDgen(thing->ID);
        thing->clear_client_data();
        graph().add(thing, thing->m_tGraphID, false);
        graph().attach(*holder, smart_cast<CSE_ALifeInventoryItem*>(thing), thing->m_tGraphID);
        if (!thing->can_save())
            unsaved.push_back(thing->ID);
    }

    // One that no game keeps ends with the level; what it held may have gone with it by its turn.
    for (const _OBJECT_ID id : unsaved)
    {
        if (CSE_ALifeDynamicObject* const thing = objects().object(id, true))
            release(thing);
    }

    object->add_offline(update_registries);
}

void CALifeSwitchManager::switch_online(CSE_ALifeDynamicObject* object)
{
    AiTrace::put(AiTrace::Event::Switch, object->ID, 0, 0, 0, 1);
    object->switch_online();
}

void CALifeSwitchManager::switch_offline(CSE_ALifeDynamicObject* object)
{
    AiTrace::put(AiTrace::Event::Switch, object->ID);
    object->switch_offline();
}

bool CALifeSwitchManager::synchronize_location(CSE_ALifeDynamicObject* I)
{
    // check if we do not use ai locations
    if (!I->used_ai_locations())
        return (true);

    // check if we are not attached
    if (0xffff != I->ID_Parent)
        return (true);

    // check if we are not online and have an invalid level vertex id
    if (!I->m_bOnline && !ai().level_graph().valid_vertex_id(I->m_tNodeID))
        return (true);

    return ((*I).synchronize_location());
}

void CALifeSwitchManager::try_switch_online(CSE_ALifeDynamicObject* I)
{
    // so, the object is offline
    // checking if the object is not attached
    if (0xffff != I->ID_Parent)
    {
// so, object is attached
// checking if parent is offline too
        return;
    }


    I->try_switch_online();

    if (!I->m_bOnline && !I->keep_saved_data_anyway())
        I->clear_client_data();
}

void CALifeSwitchManager::try_switch_offline(CSE_ALifeDynamicObject* I)
{
    // checking if the object is not attached
    if (0xffff != I->ID_Parent)
    {
        return;
    }

    I->try_switch_offline();
}

void CALifeSwitchManager::switch_object(CSE_ALifeDynamicObject* I)
{
    // Queue instead of releasing: release() recursively frees the object with its children
    // and erases them from the level registry this function is being called from. A child
    // freed here can still be ahead in the traversal, so its stale pointer would be
    // dereferenced on a later step. IDs are queued, not pointers: while the queue waits,
    // the object may be released for another reason.
    if (I->redundant())
    {
        m_pending_release.push_back(I->ID);
        return;
    }

    if (!synchronize_location(I))
        return;

    if (I->m_bOnline)
        try_switch_offline(I);
    else
        try_switch_online(I);

    if (I->redundant())
        m_pending_release.push_back(I->ID);
}

void CALifeSwitchManager::flush_pending_release()
{
    if (m_pending_release.empty())
        return;

    // Swap into a local vector: release() is recursive, nothing may append to the vector
    // being iterated. IDs queued while flushing wait for the next safe cycle.
    OBJECT_VECTOR pending;
    pending.swap(m_pending_release);

    for (const ALife::_OBJECT_ID id : pending)
    {
        // The object may be gone already, released together with its parent while queued.
        CSE_ALifeDynamicObject* object = objects().object(id, true);
        if (!object)
            continue;

        release(object);
    }
}
