// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "alife/held_things.h"

#include "alife/alife_object_registry.h"
#include "alife/container_rules.h"
#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects_ALife.h"
#include "alife/xrServer_Objects_ALife_Items.h"
#include "base/alife_space.h"

xr_vector<HeldThing> things_of(const CALifeObjectRegistry& world, CSE_ALifeDynamicObject& holder)
{
    xr_vector<HeldThing> things;
    const auto add = [&](CSE_ALifeDynamicObject& from) {
        for (const ALife::_OBJECT_ID id : from.children)
        {
            // The level's own things, rockets and bolts, are no objects of the simulation.
            CSE_ALifeDynamicObject* const thing = world.object(id, true);
            if (thing && thing->ID_Parent == from.ID && smart_cast<CSE_ALifeInventoryItem*>(thing))
                things.push_back({ thing, &from });
        }
    };
    add(holder);
    for (size_t i = 0; i < things.size(); ++i)
        add(*things[i].thing);
    return things;
}

CSE_ALifeDynamicObject& outermost_holder(const CALifeObjectRegistry& world, CSE_ALifeDynamicObject& thing)
{
    CSE_ALifeDynamicObject* top = &thing;
    while (top->ID_Parent != ALife::_OBJECT_ID(-1))
    {
        CSE_ALifeDynamicObject* const holder = world.object(top->ID_Parent, true);
        if (!holder)
            break;
        top = holder;
    }
    return *top;
}

bool may_stay_inside(
    const CALifeObjectRegistry& world, const CSE_ALifeDynamicObject& container, const CSE_ALifeDynamicObject& thing)
{
    const item_container::Rules* const rules = item_container::rules(container.s_name);
    if (!rules || !item_container::fits(*rules, thing.s_name))
        return false;

    u32 before = 0;
    for (const ALife::_OBJECT_ID id : container.children)
    {
        if (id == thing.ID)
            break;
        if (const CSE_ALifeDynamicObject* const other = world.object(id, true))
            before += item_container::fits(*rules, other->s_name);
    }
    return before < rules->count;
}
