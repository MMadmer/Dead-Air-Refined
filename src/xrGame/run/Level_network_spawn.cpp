#include "pch_script.h"
#include "object/Level.h"
#include "base/ai_space.h"
#include "xrAICore/Navigation/game_level_cross_table.h"
#include "xrAICore/Navigation/level_graph.h"
#include "object/client_spawn_manager.h"
#include "xrCore/Hitches.h"
#include "xrEngine/xr_object.h"
#include "xrEngine/IGame_Persistent.h"
#include "base/game_event.h"
#include "object/GameObject.h"
#include "base/message_queue.h"
#include "object/parts/object_parts.h"
#include "player/Actor.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"
#include "alife/xrServer.h"
#include "base/xrMessages.h"
#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects.h"
#include "alife/xrServer_Objects_ALife.h"
#include "alife/xrServer_Objects_ALife_Items.h"
#include "base/xrServer_Space.h"

void CLevel::cl_Process_Spawn(const SpawnNotice& spawn)
{
    const auto awaited = [this, &spawn]() -> CSE_Abstract*
    {
        CSE_Abstract* const entity = Server->ID_to_entity(spawn.id);
        return entity && entity->spawn_ticket == spawn.ticket ? entity : nullptr;
    };

    CSE_Abstract* entity = awaited();
    if (!entity)
        return;

    if (const CSE_Abstract* holder = Server->ID_to_entity(entity->ID_Parent); holder && holder->spawn_ticket)
    {
        cl_Process_Spawn({ holder->ID, spawn.at_once, holder->spawn_ticket });
        entity = awaited(); // the holder's own spawn may have done away with what he holds
        if (!entity)
            return;
    }

    const xrServer::Held held(*Server, *entity);
    entity->spawn_ticket = 0;
    if (!entity->match_configuration())
        return;
    MakeObject(*entity);

    // What a save keeps of the object is written anew by the object itself.
    const CSE_ALifeObject* const kept = smart_cast<CSE_ALifeObject*>(entity);
    if (!kept || !kept->keep_saved_data_anyway())
        entity->client_data.clear();
}

void CLevel::g_cl_Spawn(LPCSTR name, u8 rp, u16 flags, Fvector pos)
{
    // Create
    CSE_Abstract* E = F_entity_Create(name);
    VERIFY(E);

    // Fill
    E->s_name = name;
    E->set_name_replace("");
    E->s_RP = rp;
    E->ID = 0xffff;
    E->ID_Parent = 0xffff;
    E->ID_Phantom = 0xffff;
    E->s_flags.assign(flags);
    E->RespawnTime = 0;
    E->o_Position = pos;

    // Send
    NET_Packet P;
    E->Spawn_Write(P, TRUE);
    Send(P);

    // Destroy
    F_entity_Destroy(E);
}

void CLevel::MakeObject(CSE_Abstract& entity)
{
    const Hitches::Scope work(Hitches::Work::Spawn, entity.s_name.c_str());
    if (IGameObject* existing = Objects.net_Find(entity.ID))
    {
        if (!existing->getDestroy())
            FATAL(make_string("Attempted to spawn duplicate live object [%s][%u]",
                existing->cName().c_str(), existing->ID()).c_str());

        Msg("[%s]: finishing queued destruction of %s[%u] before ID reuse",
            __FUNCTION__, existing->cName().c_str(), existing->ID());
        Objects.ProcessDestroyQueue();
        R_ASSERT2(!Objects.net_Find(entity.ID), "Queued object still exists after ProcessDestroyQueue");
    }

    IGameObject* O = Objects.Create(entity.s_name.c_str());
    if (!O)
        FATAL(make_string("Object factory returned no instance for spawn section [%s]", entity.s_name.c_str()).c_str());

    if (!O->net_Spawn(&entity))
    {
        O->net_Destroy();
        client_spawn_manager().clear(O->ID());
        Objects.Destroy(O);
        Msg("! Failed to spawn entity '%s'", entity.s_name.c_str());
        return;
    }

    client_spawn_manager().callback(O);
    if (entity.s_flags.is(M_SPAWN_OBJECT_ASPLAYER))
    {
        if (CGameObject* current = smart_cast<CGameObject*>(CurrentEntity()))
            current->On_B_NotCurrentEntity();
        SetEntity(O); // do not switch !!!
        if (CActor* const player = smart_cast<CActor*>(O))
            player->TakeView();
    }

    if (entity.ID_Parent != 0xffff)
        cl_Process_Event({ GE_OWNERSHIP_TAKE, entity.ID_Parent, GameEvent::Object{ O->ID() } });

    // What was heard so far may have been the end of the object.
    if (const CGameObject* const made = smart_cast<CGameObject*>(O); made && !made->getDestroy() && made->parts())
        made->parts()->spawned();
}

CSE_Abstract* CLevel::spawn_item(
    LPCSTR section, const Fvector& position, u32 level_vertex_id, u16 parent_id, bool return_item)
{
    CSE_Abstract* abstract = F_entity_Create(section);
    R_ASSERT3(abstract, "Cannot find item with section", section);
    CSE_ALifeDynamicObject* dynamic_object = smart_cast<CSE_ALifeDynamicObject*>(abstract);
    if (dynamic_object && ai().get_level_graph())
    {
        dynamic_object->m_tNodeID = level_vertex_id;
        if (ai().level_graph().valid_vertex_id(level_vertex_id) && ai().get_game_graph() && ai().get_cross_table())
            dynamic_object->m_tGraphID = ai().cross_table().vertex(level_vertex_id).game_vertex_id();
    }

    //оружие спавним с полным магазинои
    CSE_ALifeItemWeapon* weapon = smart_cast<CSE_ALifeItemWeapon*>(abstract);
    if (weapon)
        weapon->set_ammo_elapsed(weapon->get_ammo_magsize());

    // Fill
    abstract->s_name = section;
    abstract->set_name_replace(section);
    abstract->o_Position = position;
    abstract->s_RP = 0xff;
    abstract->ID = 0xffff;
    abstract->ID_Parent = parent_id;
    abstract->ID_Phantom = 0xffff;
    abstract->s_flags.assign(M_SPAWN_OBJECT_LOCAL);
    abstract->RespawnTime = 0;

    if (!return_item)
    {
        NET_Packet P;
        abstract->Spawn_Write(P, TRUE);
        Send(P);
        F_entity_Destroy(abstract);
        return (nullptr);
    }
    else
        return (abstract);
}
