#include "pch_script.h"
#include "alife/xrServer.h"
#include "base/xrMessages.h"
#include "base/ai_space.h"
#include "alife/alife_simulator.h"
#include "alife/game_sv_base.h"
#include "xrEngine/GameFont.h"
#include "xrEngine/PerformanceAlert.hpp"
#include "alife/alife_storage_manager.h"
#include "alife/alife_switch_manager.h"
#include "alife/alife_update_manager.h"
#include "base/game_event.h"
#include "Include/xrAPI/IPerformanceAlert.hpp"
#include "alife/IPlayedLevel.h"
#include "base/message_queue.h"
#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects.h"
#include "base/xrServer_Space.h"

xrServer::~xrServer() { entities.clear(); }

void xrServer::Connect(shared_str& options)
{
    game = xr_new<game_sv_GameState>(*this);
    game->Create(options);
}

void xrServer::Disconnect()
{
    SLS_Clear();
    xr_delete(game);
}

CSE_Abstract* xrServer::ID_to_entity(u16 ID) const
{
    if (ID == 0xffff)
        return nullptr;
    const auto it = entities.find(ID);
    return it != entities.end() ? it->second : nullptr;
}

void xrServer::Update()
{
    stats.Update.Begin();

    game->Update();

    stats.Update.End();
}

void xrServer::Tell(const GameEvent& event)
{
    if (m_client)
        played_level()->Hear(event);
}

void xrServer::Tell(const SpawnNotice& spawn)
{
    if (m_client)
        played_level()->Hear(spawn);
}

void xrServer::Tell(const LevelRestart& restart)
{
    if (m_client)
        played_level()->Hear(restart);
}

void xrServer::Enter(CSE_Abstract& entity)
{
    entity.owner = m_client.get();
    if (m_client && entity.s_flags.is(M_SPAWN_OBJECT_ASPLAYER))
        m_client->owner = &entity;
    entities.emplace(entity.ID, &entity);
}

void xrServer::Announce(CSE_Abstract& entity, const bool at_once)
{
    if (!m_client)
        return;
    entity.spawn_ticket = ++m_last_ticket;
    Tell(SpawnNotice{ entity.ID, at_once, entity.spawn_ticket });
}

void xrServer::ConnectPlayer()
{
    m_client = xr_make_unique<xrClientData>();

    for (const auto& [id, entity] : entities)
    {
        if (entity->s_flags.is(M_SPAWN_OBJECT_PHANTOM))
            continue;
        entity->owner = m_client.get();
        if (entity->s_flags.is(M_SPAWN_OBJECT_ASPLAYER))
        {
            m_client->owner = entity;
            entity->set_name_replace("");
        }
        Announce(*entity, true);
    }

    game->StartClock();
}

xrServer::Held::Held(xrServer& server, CSE_Abstract& entity) : m_server(server), m_entity(&entity)
{
    VERIFY(!server.m_held);
    server.m_held = this;
}

xrServer::Held::~Held()
{
    m_server.m_held = nullptr;
    if (m_destroyed)
        F_entity_Destroy(m_entity);
}

void xrServer::OnMessage(NET_Packet& P)
{
    u16 type;
    P.r_begin(type);
    switch (type)
    {
    case M_UPDATE: Process_update(P); break;
    case M_SPAWN: Process_spawn(P); break;
    case M_EVENT:
        if (const std::optional<GameEvent> event = GameEvent::Read(P))
            Apply(*event);
        break;
    case M_EVENT_PACK:
    {
        NET_Packet event;
        while (!P.r_eof())
        {
            event.B.count = P.r_u8();
            P.r(&event.B.data, event.B.count);
            OnMessage(event);
        }
        break;
    }
    case M_SWITCH_DISTANCE:
        if (ai().get_alife())
            game->alife().set_switch_distance(P.r_float());
        break;
    case M_CHANGE_LEVEL:
        if (!ai().get_alife() || game->alife().change_level(P))
            Tell(LevelRestart{});
        break;
    case M_SAVE_GAME:
        if (ai().get_alife())
        {
            shared_str name;
            P.r_stringZ(name);
            const bool update_name = !!P.r_u8();
            game->alife().request_save(name.c_str(), update_name, P.r_eof() || P.r_u8());
        }
        break;
    case M_LOAD_GAME:
    {
        shared_str name;
        P.r_stringZ(name);
        LoadGame(name);
        break;
    }
    case M_RELOAD_GAME: Tell(LevelRestart{}); break;
    case M_SAVE_PACKET: Process_save(P); break;
    }

}

void xrServer::LoadGame(const shared_str& name)
{
    if (!ai().get_alife() || game->alife().load_game(name.c_str(), true))
        Tell(LevelRestart{ name });
}

u16 xrServer::PerformIDgen(const u16 ID)
{
    if (ID != ObjectIds::Invalid)
    {
        R_ASSERT2(m_ids.Take(ID), "Requesting ID has already been used!");
        return ID;
    }
    const u16 id = m_ids.Take();
    R_ASSERT2(id != ObjectIds::Invalid, "Not enough IDs");
    return id;
}

CSE_Abstract* xrServer::entity_Create(pcstr name) { return F_entity_Create(name); }

void xrServer::entity_Destroy(CSE_Abstract*& P)
{
    R_ASSERT(P);
    entities.erase(P->ID);
    FreeID(P->ID);

    if (P->owner && P->owner->owner == P)
        P->owner->owner = nullptr;
    P->owner = nullptr;
    P->spawn_ticket = 0;

    if (ai().get_alife() && P->m_bALifeControl)
        return;
    if (m_held && m_held->m_entity == P)
    {
        m_held->m_destroyed = true;
        P = nullptr;
    }
    else
        F_entity_Destroy(P);
}

void xrServer::DumpStatistics(IGameFont& font, IPerformanceAlert* /*alert*/)
{
    stats.FrameEnd();
    font.OutNext("Server:");
    font.OutNext("- update:     %2.2fms, %d", stats.Update.result, stats.Update.count);
    stats.FrameStart();
}

shared_str xrServer::level_name(const shared_str& server_options) const { return game->level_name(server_options); }
