#include "pch_script.h"
#include "xrServer_Objects_ALife_All.h"
#include "Level.h"
#include "game_cl_base.h"
#include "ai_space.h"
#include "xrAICore/Navigation/game_level_cross_table.h"
#include "xrAICore/Navigation/level_graph.h"
#include "client_spawn_manager.h"
#include "xrCore/Hitches.h"
#include "xrEngine/xr_object.h"
#include "xrEngine/IGame_Persistent.h"

void CLevel::cl_Process_Spawn(NET_Packet& P)
{
    // Begin analysis
    shared_str s_name;
    P.r_stringZ(s_name);

    // Create DC (xrSE)
    CSE_Abstract* E = F_entity_Create(s_name.c_str());
    R_ASSERT2(E, s_name.c_str());

    E->Spawn_Read(P);
    if (E->s_flags.is(M_SPAWN_UPDATE))
        E->UPDATE_Read(P);

    if (!E->match_configuration())
    {
        F_entity_Destroy(E);
        return;
    }
    // force object to be local for server client
    E->s_flags.set(M_SPAWN_OBJECT_LOCAL, TRUE);

    g_sv_Spawn(E);
    F_entity_Destroy(E);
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

void CLevel::g_sv_Spawn(CSE_Abstract* E)
{
    const Hitches::Scope work(Hitches::Work::Spawn, E->s_name.c_str());
    if (IGameObject* existing = Objects.net_Find(E->ID))
    {
        if (!existing->getDestroy())
            FATAL(make_string("Attempted to spawn duplicate live object [%s][%u]",
                existing->cName().c_str(), existing->ID()).c_str());

        Msg("[%s]: finishing queued destruction of %s[%u] before ID reuse",
            __FUNCTION__, existing->cName().c_str(), existing->ID());
        Objects.ProcessDestroyQueue();
        R_ASSERT2(!Objects.net_Find(E->ID), "Queued object still exists after ProcessDestroyQueue");
    }

    IGameObject* O = Objects.Create(E->s_name.c_str());
    if (!O)
        FATAL(make_string("Object factory returned no instance for spawn section [%s]", E->s_name.c_str()).c_str());

    if (!O->net_Spawn(E))
    {
        O->net_Destroy();
        client_spawn_manager().clear(O->ID());
        Objects.Destroy(O);
        Msg("! Failed to spawn entity '%s'", E->s_name.c_str());
    }
    else
    {
        client_spawn_manager().callback(O);
        if ((E->s_flags.is(M_SPAWN_OBJECT_LOCAL)) && (E->s_flags.is(M_SPAWN_OBJECT_ASPLAYER)))
        {
            if (CurrentEntity())
            {
                CGameObject* pGO = smart_cast<CGameObject*>(CurrentEntity());
                if (pGO)
                    pGO->On_B_NotCurrentEntity();
            }
            SetEntity(O); // do not switch !!!
        }

        if (0xffff != E->ID_Parent)
        {
            NET_Packet GEN;
            GEN.write_start();
            GEN.read_start();
            GEN.w_u16(u16(O->ID()));
            cl_Process_Event(E->ID_Parent, GE_OWNERSHIP_TAKE, GEN);
        }
    }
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
        weapon->a_elapsed = weapon->get_ammo_magsize();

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
