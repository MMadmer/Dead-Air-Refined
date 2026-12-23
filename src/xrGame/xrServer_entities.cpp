#include "StdAfx.h"
#include "xrServer.h"
#include "xrMessages.h"
#include "xrServer_Objects.h"
#include "game_sv_base.h"

CSE_Abstract* xrServer::Process_spawn(NET_Packet& P, CSE_Abstract* existing)
{
    CSE_Abstract* E = existing;
    if (!E)
    {
        string64 s_name;
        P.r_stringZ_s(s_name);
        E = entity_Create(s_name);
        R_ASSERT3(E, "Can't create entity.", s_name);
        E->Spawn_Read(P);
        if (!E->m_gameType.MatchType(eGameIDSingle) || !E->match_configuration())
        {
            Msg("- SERVER: Entity [%s] incompatible with current game type.", E->s_name.c_str());
            F_entity_Destroy(E);
            return nullptr;
        }
    }
    else
        VERIFY(E->m_bALifeControl);

    CSE_Abstract* parent{};
    if (E->ID_Parent != 0xffff)
    {
        parent = ID_to_entity(E->ID_Parent);
        if (!parent)
        {
            R_ASSERT(!existing);
            F_entity_Destroy(E);
            return nullptr;
        }
    }

    E->ID = PerformIDgen(E->ID);
    E->owner = m_client.get();
    entities.emplace(E->ID, E);
    if (m_client && E->s_flags.is(M_SPAWN_OBJECT_ASPLAYER))
        m_client->owner = E;
    E->s_RP = 0xFE; // the position is the packet's own

    if (!existing)
    {
        game->OnCreate(E->ID);
        if (parent)
        {
            game->OnTouch(E->ID_Parent, E->ID);
            parent->children.push_back(E->ID);
        }
    }

    if (m_client)
    {
        NET_Packet packet;
        E->Spawn_Write(packet, TRUE);
        if (E->s_flags.is(M_SPAWN_UPDATE))
            E->UPDATE_Write(packet);
        Send(packet);
    }
    return E;
}

void xrServer::Perform_reject(CSE_Abstract* what, CSE_Abstract* from, int delta)
{
    R_ASSERT(what && from);
    R_ASSERT(what->ID_Parent == from->ID);

    NET_Packet P;
    P.w_begin(M_EVENT);
    P.w_u32(Device.dwTimeGlobal - delta);
    P.w_u16(GE_OWNERSHIP_REJECT);
    P.w_u16(from->ID);
    P.w_u16(what->ID);
    P.w_u8(1);

    Process_event_reject(P, from->ID, what->ID);
}

void xrServer::Perform_destroy(CSE_Abstract* object)
{
    R_ASSERT(object);
    R_ASSERT(object->ID_Parent == 0xffff);

    while (!object->children.empty())
    {
        CSE_Abstract* child = ID_to_entity(object->children.back());
        if (!child)
        {
            Msg("! [%s] lists a child [%d] that does not exist, skipped", object->name_replace(), object->children.back());
            object->children.pop_back();
            continue;
        }
        Perform_reject(child, object, 2 * NET_Latency);
        Perform_destroy(child);
    }

    const u16 object_id = object->ID;
    entity_Destroy(object);

    NET_Packet P;
    P.w_begin(M_EVENT);
    P.w_u32(Device.dwTimeGlobal - 2 * NET_Latency);
    P.w_u16(GE_DESTROY);
    P.w_u16(object_id);
    Send(P);
}

void xrServer::SLS_Default()
{
    if (game->has_simulator())
    {
        game->sls_default();
        return;
    }

    string_path fn_spawn;
    if (!FS.exist(fn_spawn, "$level$", "level.spawn"))
        return;

    IReader* SP = FS.r_open(fn_spawn);
    NET_Packet P;
    u32 S_id;
    for (IReader* S = SP->open_chunk_iterator(S_id); S; S = SP->open_chunk_iterator(S_id, S))
    {
        P.B.count = S->length();
        S->r(P.B.data, P.B.count);

        u16 ID;
        P.r_begin(ID);
        R_ASSERT(M_SPAWN == ID);
        Process_spawn(P);
    }
    FS.r_close(SP);
}

void xrServer::SLS_Clear()
{
    while (!entities.empty())
    {
        const auto root = std::find_if(entities.begin(), entities.end(),
            [](const auto& entry) { return entry.second->ID_Parent == 0xffff; });
        if (root != entities.end())
        {
            Perform_destroy(root->second);
            continue;
        }

        for (const auto& [id, entity] : entities)
        {
            if (entity)
                Msg("! ERROR: can't destroy object [%d][%s] with parent [%d]", entity->ID,
                    entity->s_name.size() ? entity->s_name.c_str() : "unknown", entity->ID_Parent);
            else
                Msg("! ERROR: can't destroy entity [%d][?] with parent[?]", id);
        }
        Msg("! ERROR: FATAL: can't delete all entities !");
        entities.clear();
    }
}
