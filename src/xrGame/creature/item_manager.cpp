////////////////////////////////////////////////////////////////////////////
//	Module 		: item_manager.cpp
//	Created 	: 27.12.2003
//  Modified 	: 27.12.2003
//	Author		: Dmitriy Iassenev
//	Description : Item manager
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "item/item_manager.h"
#include "item/inventory_item.h"
#include "creature/CustomMonster.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "xrAICore/Navigation/level_graph.h"
#include "level/restricted_object.h"
#include "creature/movement_manager.h"
#include "base/ai_space.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "creature/stalker_movement_manager_smart_cover.h"
#include "object/GameObject.h"
#include "xrEngine/ObjectRef.h"

CItemManager::CItemManager(CCustomMonster* object)
{
    VERIFY(object);
    m_object = object;

    m_stalker = smart_cast<CAI_Stalker*>(m_object);
}

bool CItemManager::is_useful(const CGameObject* object) const { return (m_object->useful(this, object)); }
bool CItemManager::useful(const CGameObject* object) const
{
    if (!inherited::is_useful(object))
        return (false);

    if (m_object->getDestroy())
        return (false);

    // we do not want to keep in memory attached objects
    if (m_object->H_Parent())
        return (false);

    if (!const_cast<CGameObject*>(object)->UsedAI_Locations())
        return (false);

    if (!m_object->movement().restrictions().accessible(object->Position()))
        return (false);

    if (!m_object->movement().restrictions().accessible(object->ai_location().level_vertex_id()))
        return (false);

    const CInventoryItem* inventory_item = smart_cast<const CInventoryItem*>(object);
    if (inventory_item && !inventory_item->useful_for_NPC())
        return (false);

    if (m_stalker && (!m_stalker->can_take(inventory_item) ||
                         !m_stalker->movement().restrictions().accessible(inventory_item->object().Position())))
        return (false);

    if (!ai().get_level_graph())
        return (false);

    if (!ai().level_graph().valid_vertex_id(object->ai_location().level_vertex_id()))
        return (false);

    if (!ai().level_graph().inside(object->ai_location().level_vertex_id(), inventory_item->object().Position()))
        return (false);

    return (true);
}

float CItemManager::do_evaluate(const CGameObject* object) const
{
    VERIFY3(m_object->movement().restrictions().accessible(object->ai_location().level_vertex_id()), m_object->cName().c_str(),
        object->cName().c_str());
    return (m_object->evaluate(this, object));
}

float CItemManager::evaluate(const CGameObject* object) const
{
    const CInventoryItem* inventory_item = smart_cast<const CInventoryItem*>(object);
    VERIFY(inventory_item);
    VERIFY(inventory_item->useful_for_NPC());
    return (1000000.f - (float)inventory_item->Cost());
}

void CItemManager::update()
{
#ifdef DEBUG
    OBJECTS::const_iterator I = m_objects.begin();
    OBJECTS::const_iterator E = m_objects.end();
    for (; I != E; ++I)
        VERIFY3(m_object->movement().restrictions().accessible((*I)->ai_location().level_vertex_id()),
            m_object->cName().c_str(), (*I)->cName().c_str());
#endif // DEBUG

    inherited::update();

    VERIFY3(!selected() || m_object->movement().restrictions().accessible(selected()->ai_location().level_vertex_id()),
        m_object->cName().c_str(), selected() ? selected()->cName().c_str() : "<no selected item>");
}

void CItemManager::on_restrictions_change()
{
    if (!m_selected)
        return;

    if (!m_object->movement().restrictions().accessible(m_selected->ai_location().level_vertex_id()))
    {
        m_selected = nullptr;
        return;
    }

    if (m_object->movement().restrictions().accessible(m_selected->Position()))
        return;

    m_selected = nullptr;
}
