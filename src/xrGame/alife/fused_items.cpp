// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"
#include "alife/fused_items.h"

#include "alife/alife_graph_registry.h"
#include "alife/alife_object_registry.h"
#include "alife/alife_simulator_base.h"
#include "alife/container_rules.h"
#include "alife/held_things.h"
#include "alife/xrServer.h"
#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects_ALife.h"
#include "alife/xrServer_Objects_ALife_Items.h"
#include "alife/xrServer_Objects_Abstract.h"
#include "base/alife_space.h"
#include "base/game_event.h"
#include "base/xrMessages.h"
#include "base/xrServer_Space.h"
#include "xrCore/net_utils.h"
#include "xrCore/xr_ini.h"
#include "xrScriptEngine/script_engine.hpp"

#include <algorithm>
#include <cstring>
#include <utility>

namespace
{
constexpr u16 nobody = 0xffff;

// What an item wrote of itself on the level begins the same whatever its class: the state of the body, the place in the
// inventory, the condition, the bones (CPhysicsShellHolder::save, CInventoryItem::save).
constexpr size_t place_at = sizeof(u8), condition_at = place_at + sizeof(u16), bones_at = condition_at + sizeof(float);

template <typename Value>
Value read_at(const xr_vector<u8>& record, const size_t at)
{
    Value value;
    std::memcpy(&value, record.data() + at, sizeof(value));
    return value;
}

// The game's scripts keep a weight of their own for every artefact, and that of a pair with a shield counts the
// container in (se_artefact.script).
void lighten(CSE_ALifeDynamicObject& item, const shared_str& pair, const shared_str& container)
{
    if (!GEnv.ScriptEngine || !pSettings->line_exist(pair, "antirad"))
        return;
    luabind::object self(GEnv.ScriptEngine->lua(), &item);
    const luabind::object weight = self["weight"];
    if (luabind::type(weight) != LUA_TNUMBER)
        return;
    const float own = luabind::object_cast<float>(weight) - pSettings->r_float(container, "inv_weight");
    if (own > 0.f)
        self["weight"] = own;
}

pcstr binding_of(const shared_str& section)
{
    return pSettings->read_if_exists<pcstr>(section.c_str(), "script_binding", "");
}

CSE_ALifeInventoryItem* as_item(CSE_ALifeDynamicObject* const object)
{
    return object ? smart_cast<CSE_ALifeInventoryItem*>(object) : nullptr;
}
} // namespace

void fused_items::hand_over(
    CSE_ALifeDynamicObject& pair, CSE_ALifeDynamicObject& item, CSE_ALifeDynamicObject& container)
{
    CSE_ALifeInventoryItem& inside = *as_item(&item);
    const bool same_class = item.m_tClassID == pair.m_tClassID;
    if (same_class)
    {
        // The model of the pair is the container's.
        CSE_Visual* const visual = smart_cast<CSE_Visual*>(&item);
        const shared_str model = visual ? visual->visual_name : shared_str{};
        NET_Packet state;
        pair.STATE_Write(state);
        item.STATE_Read(state, u16(state.B.count));
        if (visual)
            visual->visual_name = model;
        lighten(item, pair.s_name, container.s_name);
    }
    else
    {
        inside.m_fCondition = as_item(&pair)->m_fCondition;
        item.m_ini_string = pair.m_ini_string;
        item.m_story_id = pair.m_story_id;
        item.m_spawn_story_id = pair.m_spawn_story_id;
        item.m_flags = pair.m_flags;
    }

    item.m_tSpawnID = pair.m_tSpawnID;
    // A name nobody gave begins with the section.
    if (std::strncmp(pair.name_replace(), pair.s_name.c_str(), pair.s_name.size()))
        item.set_name_replace(pair.name_replace());

    container.o_Angle = pair.o_Angle;
    container.m_flags = pair.m_flags;

    const xr_vector<u8>& record = pair.client_data;
    if (record.size() <= bones_at)
        return;
    inside.m_fCondition = read_at<float>(record, condition_at);
    as_item(&container)->m_inventory_place = read_at<u16>(record, place_at);
    // The rest is read by the class of the object and by its binder, and the bones are those of the container's model.
    if (same_class && !record[bones_at] && !xr_strcmp(binding_of(item.s_name), binding_of(pair.s_name)))
    {
        item.client_data = record;
        std::fill_n(item.client_data.begin() + place_at, sizeof(u16), u8(0));
    }
}

void CALifeSimulatorBase::settle_items()
{
    // Whatever is made or moved here is looked at as well: a thing goes outwards, a name gets shorter.
    while (!m_unsettled.empty())
    {
        for (const ALife::_OBJECT_ID id : std::exchange(m_unsettled, {}))
        {
            CSE_ALifeDynamicObject* const object = objects().object(id, true);
            if (!as_item(object))
                continue;

            shared_str item, container;
            if (item_container::split_fused(object->s_name.c_str(), item, container))
            {
                take_apart(*object, item, container);
                continue;
            }
            CSE_ALifeDynamicObject* const holder =
                object->ID_Parent == nobody ? nullptr : objects().object(object->ID_Parent, true);
            if (as_item(holder) && !may_stay_inside(objects(), *holder, *object))
                put_out(*object, *holder);
        }
    }
}

void CALifeSimulatorBase::take_apart(
    CSE_ALifeDynamicObject& pair, const shared_str& item_section, const shared_str& container_section)
{
    const CSE_ALifeDynamicObject& place = outermost_holder(objects(), pair);
    const auto make = [&](const shared_str& section) {
        return smart_cast<CSE_ALifeDynamicObject*>(
            spawn_item(section.c_str(), place.o_Position, place.m_tNodeID, place.m_tGraphID, nobody, false));
    };
    CSE_ALifeDynamicObject* const container = make(container_section);
    CSE_ALifeDynamicObject* const item = make(item_section);
    R_ASSERT3(as_item(container) && as_item(item), "The halves of the pair are no items", pair.s_name.c_str());

    fused_items::hand_over(pair, *item, *container);
    for (CSE_ALifeDynamicObject* const half : {container, item})
    {
        half->m_tGraphID = place.m_tGraphID;
        half->m_tNodeID = place.m_tNodeID;
        half->m_fDistance = place.m_fDistance;
    }
    container->ID_Parent = pair.ID_Parent;

    // The pair goes first: the story it may be a part of has one object of a name.
    const bool online = pair.m_bOnline;
    if (online)
        server().Destroy(pair, true);
    else
        release(&pair);

    const CSE_ALifeDynamicObject* const held = join(*container, online);
    item->ID_Parent = held ? held->ID : nobody;
    join(*item, online);
}

// A made object enters the world: by itself, or through the server where its place is on the level; it is another
// object then.
CSE_ALifeDynamicObject* CALifeSimulatorBase::join(CSE_ALifeDynamicObject& made, const bool online)
{
    if (!online)
    {
        register_object(&made, true);
        return &made;
    }

    NET_Packet packet;
    packet.w_begin(M_SPAWN);
    packet.w_stringZ(made.s_name);
    made.Spawn_Write(packet, FALSE);
    server().FreeID(made.ID);
    CSE_Abstract* entity = &made;
    F_entity_Destroy(entity);

    u16 type;
    packet.r_begin(type);
    return smart_cast<CSE_ALifeDynamicObject*>(server().Process_spawn(packet));
}

// What its container takes no more goes to whoever holds the container, or lies where it lies.
void CALifeSimulatorBase::put_out(CSE_ALifeDynamicObject& object, CSE_ALifeDynamicObject& container)
{
    Msg("* [%s] does not fit into [%s] and is taken out", object.name_replace(), container.name_replace());
    const u16 id = object.ID, owner = container.ID_Parent;
    if (object.m_bOnline)
    {
        // From hand to hand as in a trade: without a body in the world.
        const u16 leaves = owner == nobody ? u16(GE_OWNERSHIP_REJECT) : u16(GE_TRADE_SELL);
        server().Apply({ leaves, container.ID, GameEvent::Release{ id } });
        if (owner != nobody)
            server().Apply({ GE_TRADE_BUY, owner, GameEvent::Object{ id } });
    }
    else
    {
        CSE_ALifeInventoryItem* const item = as_item(&object);
        const GameGraph::_GRAPH_ID vertex = outermost_holder(objects(), container).m_tGraphID;
        graph().detach(container, item, vertex);
        if (owner != nobody)
            graph().attach(*objects().object(owner), item, vertex);
    }
    if (object.ID_Parent != container.ID)
        m_unsettled.push_back(id);
}
