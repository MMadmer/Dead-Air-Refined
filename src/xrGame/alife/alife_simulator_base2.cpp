////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_simulator_base2.cpp
//	Created 	: 25.12.2002
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife Simulator base class
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "alife/alife_simulator_base.h"
#include "alife/xrServer_Objects_ALife_Items.h"
#include "alife/alife_graph_registry.h"
#include "alife/alife_object_registry.h"
#include "alife/alife_story_registry.h"
#include "alife/alife_schedule_registry.h"
#include "alife/alife_smart_terrain_registry.h"
#include "alife/alife_group_registry.h"
#include "alife/save_extension_gameplay.h"
#include "alife/alife_level_registry.h"
#include "alife/alife_registry_container.h"
#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects_ALife.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"

using namespace ALife;

void CALifeSimulatorBase::register_object(CSE_ALifeDynamicObject* object, bool add_object)
{
    object->on_before_register();

    if (add_object)
        objects().add(object);

    graph().update(object);
    scheduled().add(object);
    story_objects().add(object->m_story_id, object);
    smart_terrains().add(object);
    groups().add(object);

    setup_simulator(object);

    CSE_ALifeInventoryItem* item = smart_cast<CSE_ALifeInventoryItem*>(object);
    if (item && item->attached())
    {
        CSE_ALifeDynamicObject* II = objects().object(item->base()->ID_Parent);

#ifdef DEBUG
        if (std::find(II->children.begin(), II->children.end(), item->base()->ID) != II->children.end())
        {
            Msg("[LSS] Specified item [%s][%d] is already attached to the specified object [%s][%d]",
                item->base()->name_replace(), item->base()->ID, II->name_replace(), II->ID);
            FATAL("[LSS] Cannot recover from the previous error!");
        }
#endif

        II->children.push_back(item->base()->ID);
        II->attach(item, true, false);
    }

    if (can_register_objects())
        object->on_register();
}

void CALifeSimulatorBase::unregister_object(CSE_ALifeDynamicObject* object, bool alife_query)
{
    object->on_unregister();

    // Sidecar state must die with its ALife generation before IDs can be reused.
    SaveExtensionGameplay::forget_object(*object);
    registry().forget(object->ID,
        smart_cast<CSE_ALifeCreatureAbstract*>(object) || smart_cast<CSE_ALifeTraderAbstract*>(object));

    CSE_ALifeInventoryItem* item = smart_cast<CSE_ALifeInventoryItem*>(object);
    if (item && item->attached())
        graph().detach(*objects().object(item->base()->ID_Parent), item,
            objects().object(item->base()->ID_Parent)->m_tGraphID, alife_query);

    objects().remove(object->ID);
    story_objects().remove(object->m_story_id);
    smart_terrains().remove(object);
    groups().remove(object);

    if (!object->m_bOnline)
    {
        graph().remove(object, object->m_tGraphID);
        scheduled().remove(object);
    }
    else if (object->ID_Parent == 0xffff)
    {
        graph().level().remove(object, true);
    }
}

void CALifeSimulatorBase::on_death(CSE_Abstract* killed, CSE_Abstract* killer)
{
    using GROUP_MEMBER = CSE_ALifeOnlineOfflineGroup::MEMBER;

    CSE_ALifeCreatureAbstract* creature = smart_cast<CSE_ALifeCreatureAbstract*>(killed);
    if (creature)
        creature->on_death(killer);

    GROUP_MEMBER* member = smart_cast<GROUP_MEMBER*>(killed);
    if (!member)
        return;

    if (member->m_group_id == 0xffff)
        return;

    groups().object(member->m_group_id).notify_on_member_death(member);
}
