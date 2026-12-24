#include "pch_script.h"
#include "xrServer.h"
#include "xrMessages.h"
#include "xrServer_Objects_ALife_All.h"
#include "Level.h"
#include "ai_space.h"
#include "alife_simulator.h"
#include "game_sv_base.h"
#include "xrEngine/GameFont.h"
#include "xrEngine/PerformanceAlert.hpp"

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
    VERIFY(verify_entities());

    game->Update();

    VERIFY(verify_entities());
    stats.Update.End();
}

void xrServer::Tell(const GameEvent& event)
{
    if (m_client)
        Level().Hear(event);
}

void xrServer::Tell(const NET_Packet& spawn)
{
    if (m_client)
        Level().Hear(spawn);
}

void xrServer::Tell(const LevelRestart& restart)
{
    if (m_client)
        Level().Hear(restart);
}

// Sends an object and, before it, whoever holds it.
void xrServer::Perform_connect_spawn(CSE_Abstract* E, NET_Packet& P)
{
    if (E->net_Processed || E->s_flags.is(M_SPAWN_OBJECT_PHANTOM))
        return;
    E->net_Processed = true;

    if (CSE_Abstract* Parent = ID_to_entity(E->ID_Parent))
        Perform_connect_spawn(Parent, P);

    const Flags16 save = E->s_flags;
    E->s_flags.set(M_SPAWN_UPDATE, TRUE);
    P.B.count = 0;
    if (!E->owner)
    {
        if (E->s_flags.is(M_SPAWN_OBJECT_ASPLAYER))
        {
            m_client->owner = E;
            E->set_name_replace("");
        }

        E->owner = m_client.get();
        E->Spawn_Write(P, TRUE);
        E->UPDATE_Write(P);

        CSE_ALifeObject* object = smart_cast<CSE_ALifeObject*>(E);
        VERIFY(object);
        if (!object->keep_saved_data_anyway())
            object->client_data.clear();
    }
    else
    {
        E->Spawn_Write(P, FALSE);
        E->UPDATE_Write(P);
    }
    E->s_flags = save;

    Tell(P);
}

void xrServer::ConnectPlayer()
{
    m_client = xr_make_unique<xrClientData>();

    for (const auto& [id, entity] : entities)
        entity->net_Processed = false;
    NET_Packet P;
    for (const auto& [id, entity] : entities)
        Perform_connect_spawn(entity, P);

    game->StartClock();
}

void xrServer::OnMessage(NET_Packet& P)
{
    VERIFY(verify_entities());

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

    VERIFY(verify_entities());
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

void xrServer::LoadGame(const shared_str& name)
{
    if (!ai().get_alife() || game->alife().load_game(name.c_str(), true))
        Tell(LevelRestart{ name });
}

CSE_Abstract* xrServer::entity_Create(pcstr name) { return F_entity_Create(name); }

void xrServer::entity_Destroy(CSE_Abstract*& P)
{
#ifdef DEBUG
    if (dbg_net_Draw_Flags.test(dbg_destroy))
        Msg("xrServer::entity_Destroy : [%d][%s][%s]", P->ID, P->name(), P->name_replace());
#endif

    R_ASSERT(P);
    entities.erase(P->ID);
    FreeID(P->ID);

    if (P->owner && P->owner->owner == P)
        P->owner->owner = nullptr;
    P->owner = nullptr;

    if (!ai().get_alife() || !P->m_bALifeControl)
        F_entity_Destroy(P);
}

#ifdef DEBUG
bool xrServer::verify_entities() const
{
    static const bool skipped = strstr(Core.Params, "-~ve");
    if (skipped)
        return true;

    xrS_entities::const_iterator I = entities.begin();
    xrS_entities::const_iterator E = entities.end();
    for (; I != E; ++I)
    {
        VERIFY2((*I).first != 0xffff, "SERVER : Invalid entity id as a map key - 0xffff");
        VERIFY2((*I).second, "SERVER : Null entity object in the map");
        VERIFY3((*I).first == (*I).second->ID,
            "SERVER : ID mismatch - map key doesn't correspond to the real entity ID", (*I).second->name_replace());
        verify_entity((*I).second);
    }
    return (true);
}

void xrServer::verify_entity(const CSE_Abstract* entity) const
{
    VERIFY(entity->m_wVersion != 0);
    if (entity->ID_Parent != 0xffff)
    {
        xrS_entities::const_iterator J = entities.find(entity->ID_Parent);
        VERIFY2(J != entities.end(),
            make_string("SERVER : Cannot find parent in the map [%s][%s]", entity->name_replace(), entity->name())
                .c_str());
        VERIFY3((*J).second, "SERVER : Null entity object in the map", entity->name_replace());
        VERIFY3((*J).first == (*J).second->ID,
            "SERVER : ID mismatch - map key doesn't correspond to the real entity ID", (*J).second->name_replace());
        VERIFY3(std::find((*J).second->children.begin(), (*J).second->children.end(), entity->ID) !=
                (*J).second->children.end(),
            "SERVER : Parent/Children relationship mismatch - Object has parent, but corresponding parent doesn't have "
            "children",
            (*J).second->name_replace());
    }

    xr_vector<u16>::const_iterator I = entity->children.begin();
    xr_vector<u16>::const_iterator E = entity->children.end();
    for (; I != E; ++I)
    {
        VERIFY3(*I != 0xffff, "SERVER : Invalid entity children id - 0xffff", entity->name_replace());
        xrS_entities::const_iterator J = entities.find(*I);
        VERIFY3(J != entities.end(), "SERVER : Cannot find children in the map", entity->name_replace());
        VERIFY3((*J).second, "SERVER : Null entity object in the map", entity->name_replace());
        VERIFY3((*J).first == (*J).second->ID,
            "SERVER : ID mismatch - map key doesn't correspond to the real entity ID", (*J).second->name_replace());
        VERIFY3((*J).second->ID_Parent == entity->ID,
            "SERVER : Parent/Children relationship mismatch - Object has children, but children doesn't have parent",
            (*J).second->name_replace());
    }
}

#endif // DEBUG

void xrServer::DumpStatistics(IGameFont& font, IPerformanceAlert* /*alert*/)
{
    stats.FrameEnd();
    font.OutNext("Server:");
    font.OutNext("- update:     %2.2fms, %d", stats.Update.result, stats.Update.count);
    stats.FrameStart();
}

shared_str xrServer::level_name(const shared_str& server_options) const { return game->level_name(server_options); }
