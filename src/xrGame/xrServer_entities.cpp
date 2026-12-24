#include "StdAfx.h"
#include "xrServer.h"
#include "game_event.h"
#include "xrServer_Objects.h"
#include "game_sv_base.h"

CSE_Abstract* xrServer::Process_spawn(NET_Packet& P)
{
    string64 s_name;
    P.r_stringZ(s_name);
    CSE_Abstract* E = entity_Create(s_name);
    R_ASSERT3(E, "Can't create entity.", s_name);
    E->Spawn_Read(P);
    if (!E->m_gameType.MatchType(eGameIDSingle) || !E->match_configuration())
    {
        Msg("- SERVER: Entity [%s] incompatible with current game type.", E->s_name.c_str());
        F_entity_Destroy(E);
        return nullptr;
    }

    CSE_Abstract* const parent = ID_to_entity(E->ID_Parent);
    if (!parent && E->ID_Parent != 0xffff)
    {
        F_entity_Destroy(E);
        return nullptr;
    }

    E->ID = PerformIDgen(E->ID);
    E->s_RP = 0xFE; // the position is the packet's own
    Enter(*E);
    game->OnCreate(E->ID);
    if (parent)
    {
        game->OnTouch(E->ID_Parent, E->ID);
        parent->children.push_back(E->ID);
    }
    Announce(*E, true);
    return E;
}

void xrServer::BringOnline(CSE_Abstract& entity)
{
    VERIFY(entity.m_bALifeControl);
    R_ASSERT(entity.ID_Parent == 0xffff || ID_to_entity(entity.ID_Parent));
    if (ID_to_entity(entity.ID))
    {
        Msg("! [%s][%u] comes to the level and is there already", entity.name_replace(), entity.ID);
        return;
    }

    entity.s_RP = 0xFE;
    Enter(entity);
    Announce(entity, false);
}

void xrServer::Perform_reject(CSE_Abstract* what, CSE_Abstract* from)
{
    R_ASSERT(what && from);
    R_ASSERT(what->ID_Parent == from->ID);

    if (Reject(from->ID, what->ID))
        Tell(GameEvent{ GE_OWNERSHIP_REJECT, from->ID, GameEvent::Release{ what->ID, true } });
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
        Perform_reject(child, object);
        Perform_destroy(child);
    }

    const u16 object_id = object->ID;
    const bool has_object = !object->spawn_ticket;
    entity_Destroy(object);
    if (has_object)
        Tell(GameEvent{ GE_DESTROY, object_id });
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
