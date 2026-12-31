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
#include "alife/held_things.h"
#include "alife/life_facts.h"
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

        II->children.push_back(item->base()->ID);
        II->attach(item, true, false);
    }

    if (item)
        m_unsettled.push_back(object->ID);

    if (can_register_objects())
    {
        object->on_register();
        LifeFacts::Registered(*object);
    }
}

void CALifeSimulatorBase::unregister_object(CSE_ALifeDynamicObject* object, bool alife_query)
{
    LifeFacts::Released(*object);
    object->on_unregister();

    // Sidecar state must die with its ALife generation before IDs can be reused.
    SaveExtensionGameplay::forget_object(*object);
    registry().forget(object->ID,
        smart_cast<CSE_ALifeCreatureAbstract*>(object) || smart_cast<CSE_ALifeTraderAbstract*>(object));

    CSE_ALifeInventoryItem* item = smart_cast<CSE_ALifeInventoryItem*>(object);
    if (item && item->attached())
    {
        CSE_ALifeDynamicObject& holder = *objects().object(item->base()->ID_Parent);
        graph().detach(holder, item, outermost_holder(objects(), holder).m_tGraphID, alife_query);
    }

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

namespace
{
// Of a death the level or a script reports: what the one who did it is. A wound that nobody dealt has no name here.
life::Cause cause_of_death(const CSE_Abstract* const killed, const CSE_Abstract* const killer)
{
    if (!killer || killer == killed)
        return life::Cause::Unknown;
    if (smart_cast<const CSE_ALifeCreatureActor*>(killer))
        return life::Cause::Player;
    if (smart_cast<const CSE_ALifeHumanAbstract*>(killer))
        return life::Cause::Person;
    if (smart_cast<const CSE_ALifeMonsterAbstract*>(killer))
        return life::Cause::Beast;
    return smart_cast<const CSE_ALifeCustomZone*>(killer) ? life::Cause::Field : life::Cause::Unknown;
}
} // namespace

void CALifeSimulatorBase::on_death(CSE_Abstract* killed, CSE_Abstract* killer)
{
    using GROUP_MEMBER = CSE_ALifeOnlineOfflineGroup::MEMBER;

    CSE_ALifeCreatureAbstract* creature = smart_cast<CSE_ALifeCreatureAbstract*>(killed);
    if (creature)
    {
        // The class of a script takes him out of his squad at once.
        LifeFacts::Died(*creature, u16(killer ? killer->ID : 0xffff), cause_of_death(killed, killer));
        creature->on_death(killer);
    }

    GROUP_MEMBER* member = smart_cast<GROUP_MEMBER*>(killed);
    if (!member)
        return;

    if (member->m_group_id == 0xffff)
        return;

    groups().object(member->m_group_id).notify_on_member_death(member);
}
