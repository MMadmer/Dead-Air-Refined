#include "StdAfx.h"
#include "xrServer.h"
#include "xrMessages.h"
#include "xrServer_Objects.h"
#include "xrServer_Objects_ALife_Items.h"
#include "xrServer_Objects_ALife_Monsters.h"
#include "game_sv_base.h"
#include "alife_simulator.h"
#include "alife_object_registry.h"
#include "ai_space.h"
#include "GameObject.h"
#include "Level.h"

namespace
{
void begin_event(NET_Packet& P, u16 type, u16 destination)
{
    P.w_begin(M_EVENT);
    P.w_u32(Level().timeServer());
    P.w_u16(type);
    P.w_u16(destination);
}

// One of the events of an M_EVENT_PACK: its size, its bytes.
void pack_event(NET_Packet& pack, const NET_Packet& event)
{
    pack.w_u8(u8(event.B.count));
    pack.w(&event.B.data, event.B.count);
}

bool lives_in_level(u16 id)
{
    IGameObject* object = Level().Objects.net_Find(id);
    if (!object || object->getDestroy())
        return false;
    CGameObject* game_object = smart_cast<CGameObject*>(object);
    return game_object && !game_object->object_removed();
}
} // namespace

void xrServer::Process_event(NET_Packet& P)
{
    u32 timestamp;
    u16 type;
    u16 destination;
    P.r_u32(timestamp);
    P.r_u16(type);
    P.r_u16(destination);

    CSE_Abstract* receiver = ID_to_entity(destination);
    if (receiver)
    {
        R_ASSERT(receiver->owner);
        receiver->OnEvent(P, type);
    }

    switch (type)
    {
    case GE_INFO_TRANSFER:
    case GE_WPN_STATE_CHANGE:
    case GE_ZONE_STATE_CHANGE:
    case GE_ACTOR_JUMPING:
    case GEG_PLAYER_ATTACH_HOLDER:
    case GEG_PLAYER_DETACH_HOLDER:
    case GEG_PLAYER_ITEM2SLOT:
    case GEG_PLAYER_ITEM2BELT:
    case GEG_PLAYER_ITEM2RUCK:
    case GE_GRENADE_EXPLODE:
    case GE_ADDON_ATTACH:
    case GE_ADDON_DETACH:
    case GE_INV_ACTION:
    case GE_CHANGE_POS:
    case GEG_PLAYER_DISABLE_SPRINT:
    case GEG_PLAYER_WEAPON_HIDE_STATE:
    case GEG_PLAYER_ACTIVATE_SLOT:
    case GEG_PLAYER_ITEM_EAT: Send(P); break;

    case GEG_PLAYER_ACTIVATEARTEFACT: Process_event_activate(P, destination, P.r_u16()); break;

    case GE_TRADE_BUY:
    case GE_OWNERSHIP_TAKE: Process_event_ownership(P, destination); break;

    case GE_TRADE_SELL:
    case GE_OWNERSHIP_REJECT:
    case GE_LAUNCH_ROCKET: Process_event_reject(P, destination, P.r_u16()); break;

    case GE_DESTROY: Process_event_destroy(P, destination, nullptr); break;

    case GE_HIT:
    case GE_HIT_STATISTIC: m_hits.Push(P); break;

    case GE_DIE: Process_event_die(P, timestamp, destination); break;

    case GE_ASSIGN_KILLER:
    {
        // The hit may come before the entity's destruction is known: there is nobody to mark then.
        const u16 id_src = P.r_u16();
        if (CSE_ALifeCreatureAbstract* creature = smart_cast<CSE_ALifeCreatureAbstract*>(receiver))
            creature->set_killer_id(id_src);
        break;
    }
    case GE_CHANGE_VISUAL:
    {
        CSE_Visual* visual = smart_cast<CSE_Visual*>(receiver);
        VERIFY(visual);
        string256 name;
        P.r_stringZ_s(name);
        visual->set_visual(name);
        break;
    }
    case GE_INSTALL_UPGRADE:
    {
        shared_str upgrade_id;
        P.r_stringZ(upgrade_id);
        if (CSE_ALifeInventoryItem* item = smart_cast<CSE_ALifeInventoryItem*>(receiver))
            item->add_upgrade(upgrade_id);
        break;
    }
    case GE_INV_BOX_STATUS:
    {
        const bool can_take = P.r_u8() == 1;
        const bool closed = P.r_u8() == 1;
        shared_str tip_text;
        P.r_stringZ(tip_text);
        if (CSE_ALifeInventoryBox* box = smart_cast<CSE_ALifeInventoryBox*>(receiver))
        {
            box->m_can_take = can_take;
            box->m_closed = closed;
            box->m_tip_text = tip_text;
        }
        break;
    }
    case GE_INV_OWNER_STATUS:
    {
        const bool can_take = P.r_u8() == 1;
        const bool closed = P.r_u8() == 1;
        if (CSE_ALifeTraderAbstract* owner = smart_cast<CSE_ALifeTraderAbstract*>(receiver))
        {
            owner->m_deadbody_can_take = can_take;
            owner->m_deadbody_closed = closed;
        }
        break;
    }
    case GE_MONEY: smart_cast<CSE_ALifeTraderAbstract*>(receiver)->m_dwMoney = P.r_u32(); break;

    case GE_TELEPORT_OBJECT: game->teleport_object(P, destination); break;
    case GE_ADD_RESTRICTION: game->add_restriction(P, destination); break;
    case GE_REMOVE_RESTRICTION: game->remove_restriction(P, destination); break;
    case GE_REMOVE_ALL_RESTRICTIONS: game->remove_all_restrictions(P, destination); break;

    default: Msg("! SV: event [%d] to [%d] is not one the server knows", type, destination); break;
    }

    VERIFY(verify_entities());
}

void xrServer::Process_event_die(NET_Packet& P, u32 timestamp, u16 id_dest)
{
    const u16 id_src = P.r_u16();

    // The hit event may come before the destroy event.
    CSE_Abstract* e_dest = ID_to_entity(id_dest);
    if (!e_dest)
        return;

    CSE_Abstract* e_src = ID_to_entity(id_src);
    VERIFY(e_src);
    if (!e_src)
    {
        Msg("! ERROR: SV: src killer not exist.");
        return;
    }
    game->on_death(e_dest, e_src);

    Send(P);

    P.w_begin(M_EVENT);
    P.w_u32(timestamp);
    P.w_u16(GE_KILL_SOMEONE);
    P.w_u16(id_src);
    P.w_u16(id_dest);
    Send(P);
}

void xrServer::Process_event_activate(NET_Packet& P, u16 id_parent, u16 id_entity)
{
    const CSE_Abstract* e_parent = ID_to_entity(id_parent);
    const CSE_Abstract* e_entity = ID_to_entity(id_entity);
    Msg("---Artefact activate (parent = %d) (item = %d)", id_parent, id_entity);

    R_ASSERT2(e_parent,
        make_string("parent not found. id_parent=%d id_entity=%d frame=%d", id_parent, id_entity, Device.dwFrame));
    R_ASSERT2(e_entity,
        make_string("entity not found. id_parent=%d id_entity=%d frame=%d", id_parent, id_entity, Device.dwFrame));

    if (e_entity->ID_Parent == 0xffff)
    {
        Msg("~ ERROR: can't activate independant object. entity[%s:%d], parent[%s:%d], section[%s]",
            e_entity->name_replace(), id_entity, e_parent->name_replace(), id_parent, e_entity->s_name.c_str());
        return;
    }
    Send(P);
}

void xrServer::Process_event_ownership(NET_Packet& P, u16 id_parent)
{
    const u16 id_entity = P.r_u16();
    CSE_Abstract* e_parent = ID_to_entity(id_parent);
    CSE_Abstract* e_entity = ID_to_entity(id_entity);
    if (!e_parent)
    {
        Msg("! ERROR on ownership: parent not found. parent_id = [%d], entity_id = [%d], frame = [%d].", id_parent,
            id_entity, Device.dwFrame);
        return;
    }
    if (!e_entity)
        return;

    for (const u16 id : { id_parent, id_entity })
    {
        if (lives_in_level(id))
            continue;
        Msg("! ERROR on ownership: %s object is not valid on sv client. parent_id = [%d], entity_id = [%d], frame = [%d]",
            id == id_parent ? "parent" : "entity", id_parent, id_entity, Device.dwFrame);
        return;
    }

    if (e_entity->ID_Parent != 0xffff)
        return;

    game->OnTouch(id_parent, id_entity);
    e_entity->ID_Parent = id_parent;
    e_parent->children.push_back(id_entity);
    Send(P);
}

bool xrServer::Process_event_reject(NET_Packet& P, u16 id_parent, u16 id_entity, bool send_message)
{
    CSE_Abstract* e_parent = ID_to_entity(id_parent);
    CSE_Abstract* e_entity = ID_to_entity(id_entity);
    if (!e_entity || !e_parent)
    {
        Msg("! ERROR on rejecting: %s not found. parent_id = [%d], entity_id = [%d], frame = [%d].",
            e_entity ? "parent" : "entity", id_parent, id_entity, Device.dwFrame);
        VERIFY(false);
        return false;
    }

    xr_vector<u16>& children = e_parent->children;
    const auto child = std::find(children.begin(), children.end(), id_entity);
    if (child == children.end())
    {
        Msg("! WARNING: SV: can't find children [%d][%s] of parent [%d][%s]", id_entity, e_entity->name_replace(),
            id_parent, e_parent->name_replace());
        return false;
    }

    if (e_entity->ID_Parent == 0xffff)
    {
        Msg("! ERROR: can't detach independant object. entity[%s][%d], parent[%s][%d], section[%s]",
            e_entity->name_replace(), id_entity, e_parent->name_replace(), id_parent, e_entity->s_name.c_str());
        return false;
    }

    if (e_entity->ID_Parent != id_parent)
    {
        Msg("! ERROR: e_entity->ID_Parent = [%d]  parent = [%d][%s]  entity_id = [%d]  frame = [%d]",
            e_entity->ID_Parent, id_parent, e_parent->name_replace(), id_entity, Device.dwFrame);
    }

    game->OnDetach(id_parent, id_entity);
    e_entity->ID_Parent = 0xffff;
    children.erase(child);

    if (send_message)
        Send(P);
    return true;
}

// What an entity holds goes with it: the whole family leaves in one pack of events, the children first.
void xrServer::Process_event_destroy(NET_Packet& P, u16 id_dest, NET_Packet* pack)
{
#ifdef DEBUG
    if (dbg_net_Draw_Flags.test(dbg_destroy))
        Msg("sv destroy object [%d] [%d]", id_dest, Device.dwFrame);
#endif

    CSE_Abstract* e_dest = ID_to_entity(id_dest);
    if (!e_dest)
    {
        Msg("! SV:ge_destroy: [%d] not found on server", id_dest);
        return;
    }
    const u16 parent_id = e_dest->ID_Parent;

    const bool own_pack = !pack;
    NET_Packet family;
    if (own_pack && (parent_id != 0xffff || !e_dest->children.empty()))
    {
        family.w_begin(M_EVENT_PACK);
        pack = &family;
    }

    while (!e_dest->children.empty())
        Process_event_destroy(P, e_dest->children.front(), pack);

    if (pack)
    {
        NET_Packet event;
        if (parent_id != 0xffff && Process_event_reject(P, parent_id, id_dest, false))
        {
            begin_event(event, GE_OWNERSHIP_REJECT, parent_id);
            event.w_u16(id_dest);
            event.w_u8(1);
            pack_event(*pack, event);
        }
        begin_event(event, GE_DESTROY, id_dest);
        pack_event(*pack, event);

        if (own_pack)
            Send(*pack);
    }
    else
        Send(P);

    if (e_dest->m_bALifeControl && ai().get_alife() && ai().alife().objects().object(id_dest, true))
        game->alife().release(e_dest, false);

    entity_Destroy(e_dest);
}

void xrServer::Process_update(NET_Packet& P)
{
    while (!P.r_eof())
    {
        const u16 ID = P.r_u16();
        const u8 size = P.r_u8();
        const u32 start = P.r_tell();

        CSE_Abstract* E = ID_to_entity(ID);
        if (!E)
        {
            P.r_advance(size);
            continue;
        }

        E->UPDATE_Read(P);
        if (P.r_tell() - start != size)
        {
            string16 clsid;
            CLSID2TEXT(E->m_tClassID, clsid);
            xrDebug::Fatal(DEBUG_INFO,
                "Size from '%s' CSE_* UPDATE_Read does not match its net_Export: "
                "r_tell() = %d, pos = %d, objectID = %d, expected = %u, actual = %u",
                clsid, P.r_tell(), start, E->ID, size, P.r_tell() - start);
        }
    }
}

void xrServer::Process_save(NET_Packet& P)
{
    while (!P.r_eof())
    {
        const u16 ID = P.r_u16();
        const u16 size = P.r_u16();
        const u32 start = P.r_tell();

        CSE_Abstract* E = ID_to_entity(ID);
        if (E)
            E->load(P);
        else
            P.r_advance(size);

        if (P.r_tell() - start != size)
        {
            Msg("! load/save mismatch, object: '%s'", E ? E->name_replace() : "unknown");
            P.r_seek(start + size);
        }
    }
}
