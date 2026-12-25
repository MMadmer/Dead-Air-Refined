#include "StdAfx.h"
#include "alife/xrServer.h"
#include "base/game_event.h"
#include "alife/xrServer_Objects_ALife_Items.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "alife/game_sv_base.h"
#include "alife/alife_simulator.h"
#include "alife/alife_object_registry.h"
#include "base/ai_space.h"
#include "object/GameObject.h"
#include "object/Level.h"
#include "alife/alife_simulator_base.h"
#include "alife/alife_update_manager.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"
#include "base/xrMessages.h"
#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects_Abstract.h"
#include "alife/xrServer_Objects_ALife.h"

namespace
{
bool lives_in_level(u16 id)
{
    IGameObject* object = Level().Objects.net_Find(id);
    if (!object || object->getDestroy())
        return false;
    CGameObject* game_object = smart_cast<CGameObject*>(object);
    return game_object && !game_object->object_removed();
}
} // namespace

void xrServer::Apply(const GameEvent& event)
{
    CSE_Abstract* const receiver = ID_to_entity(event.dest);
    switch (event.type)
    {
    case GE_TRADE_BUY:
    case GE_OWNERSHIP_TAKE:
        if (Take(event.dest, event.as<GameEvent::Object>().id))
            Tell(event);
        break;

    case GE_TRADE_SELL:
    case GE_OWNERSHIP_REJECT:
    case GE_LAUNCH_ROCKET:
        if (Reject(event.dest, event.as<GameEvent::Release>().item))
            Tell(event);
        break;

    case GE_DESTROY:
        if (receiver)
            Destroy(*receiver, true);
        else
            Msg("! SV:ge_destroy: [%d] not found on server", event.dest);
        break;

    case GE_DIE:
        if (const u16 killer = event.as<GameEvent::Object>().id; Die(event.dest, killer))
        {
            Tell(event);
            Tell(GameEvent{ GE_KILL_SOMEONE, killer, GameEvent::Object{ event.dest } });
        }
        break;

    case GEG_PLAYER_ACTIVATEARTEFACT:
        if (MayActivate(event.dest, event.as<GameEvent::Object>().id))
            Tell(event);
        break;

    case GE_WPN_STATE_CHANGE:
        if (CSE_ALifeItemWeapon* weapon = smart_cast<CSE_ALifeItemWeapon*>(receiver))
            weapon->wpn_state = event.as<GameEvent::ItemState>().state;
        Tell(event);
        break;

    // What the server alone keeps.
    case GE_ASSIGN_KILLER:
        // The hit may come before the entity's destruction is known: there is nobody to mark then.
        if (CSE_ALifeCreatureAbstract* creature = smart_cast<CSE_ALifeCreatureAbstract*>(receiver))
            creature->set_killer_id(event.as<GameEvent::Object>().id);
        break;

    case GE_CHANGE_VISUAL:
        if (CSE_Visual* visual = smart_cast<CSE_Visual*>(receiver))
            visual->set_visual(event.as<GameEvent::Name>().name.c_str());
        break;

    case GE_INSTALL_UPGRADE:
        if (CSE_ALifeInventoryItem* item = smart_cast<CSE_ALifeInventoryItem*>(receiver))
            item->add_upgrade(event.as<GameEvent::Name>().name);
        break;

    case GE_INV_BOX_STATUS:
        if (CSE_ALifeInventoryBox* box = smart_cast<CSE_ALifeInventoryBox*>(receiver))
        {
            const auto& status = event.as<GameEvent::BoxStatus>();
            box->m_can_take = status.can_take;
            box->m_closed = status.closed;
            box->m_tip_text = status.tip;
        }
        break;

    case GE_INV_OWNER_STATUS:
        if (CSE_ALifeTraderAbstract* owner = smart_cast<CSE_ALifeTraderAbstract*>(receiver))
        {
            const auto& status = event.as<GameEvent::CorpseStatus>();
            owner->m_deadbody_can_take = status.can_take;
            owner->m_deadbody_closed = status.closed;
        }
        break;

    case GE_MONEY:
        if (CSE_ALifeTraderAbstract* owner = smart_cast<CSE_ALifeTraderAbstract*>(receiver))
            owner->m_dwMoney = event.as<GameEvent::Money>().amount;
        else
            Msg("! Money for [%u], who is gone or carries none", event.dest);
        break;

    case GE_TELEPORT_OBJECT:
        if (ai().get_alife())
        {
            const auto& to = event.as<GameEvent::Teleport>();
            game->alife().teleport_object(event.dest, to.game_vertex, to.level_vertex, to.position);
        }
        break;

    case GE_ADD_RESTRICTION:
        if (ai().get_alife())
        {
            const auto& restriction = event.as<GameEvent::Restriction>();
            game->alife().add_restriction(event.dest, restriction.restrictor, restriction.type);
        }
        break;

    case GE_REMOVE_RESTRICTION:
        if (ai().get_alife())
        {
            const auto& restriction = event.as<GameEvent::Restriction>();
            game->alife().remove_restriction(event.dest, restriction.restrictor, restriction.type);
        }
        break;

    case GE_REMOVE_ALL_RESTRICTIONS:
        if (ai().get_alife())
            game->alife().remove_all_restrictions(event.dest, event.as<GameEvent::Restrictions>().type);
        break;

    default: Tell(event); break;
    }

    VERIFY(verify_entities());
}

bool xrServer::Die(u16 id, u16 id_killer)
{
    // The hit event may come before the destroy event.
    CSE_Abstract* e_dest = ID_to_entity(id);
    if (!e_dest)
        return false;

    CSE_Abstract* e_src = ID_to_entity(id_killer);
    VERIFY(e_src);
    if (!e_src)
    {
        Msg("! ERROR: SV: src killer not exist.");
        return false;
    }
    game->on_death(e_dest, e_src);
    return true;
}

bool xrServer::MayActivate(u16 id_parent, u16 id_entity) const
{
    const CSE_Abstract* e_parent = ID_to_entity(id_parent);
    const CSE_Abstract* e_entity = ID_to_entity(id_entity);
    Msg("---Artefact activate (parent = %d) (item = %d)", id_parent, id_entity);

    R_ASSERT2(e_parent,
        make_string("parent not found. id_parent=%d id_entity=%d frame=%d", id_parent, id_entity, Device.dwFrame));
    R_ASSERT2(e_entity,
        make_string("entity not found. id_parent=%d id_entity=%d frame=%d", id_parent, id_entity, Device.dwFrame));

    if (e_entity->ID_Parent != 0xffff)
        return true;

    Msg("~ ERROR: can't activate independant object. entity[%s:%d], parent[%s:%d], section[%s]",
        e_entity->name_replace(), id_entity, e_parent->name_replace(), id_parent, e_entity->s_name.c_str());
    return false;
}

// True when the parent holds the entity now and did not before, and the parent's object is to hear of it: one that is
// still to be made is given to it as it is made.
bool xrServer::Take(u16 id_parent, u16 id_entity)
{
    CSE_Abstract* e_parent = ID_to_entity(id_parent);
    CSE_Abstract* e_entity = ID_to_entity(id_entity);
    if (!e_parent)
    {
        Msg("! ERROR on ownership: parent not found. parent_id = [%d], entity_id = [%d], frame = [%d].", id_parent,
            id_entity, Device.dwFrame);
        return false;
    }
    if (!e_entity)
        return false;

    for (const CSE_Abstract* entity : { e_parent, e_entity })
    {
        if (entity->spawn_ticket || lives_in_level(entity->ID))
            continue;
        Msg("! ERROR on ownership: %s object is not valid on sv client. parent_id = [%d], entity_id = [%d], frame = [%d]",
            entity == e_parent ? "parent" : "entity", id_parent, id_entity, Device.dwFrame);
        return false;
    }

    if (e_entity->ID_Parent != 0xffff)
        return false;

    game->OnTouch(id_parent, id_entity);
    e_entity->ID_Parent = id_parent;
    e_parent->children.push_back(id_entity);
    return !e_entity->spawn_ticket;
}

// True when the parent held the entity and holds it no more, and their objects are to hear of it.
bool xrServer::Reject(u16 id_parent, u16 id_entity)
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
    if (!e_entity->spawn_ticket)
        return true;

    // Its object is still to be made: by itself then, where the holder stands.
    const IGameObject* const holder = Level().Objects.net_Find(id_parent);
    e_entity->o_Position = holder ? holder->Position() : e_parent->o_Position;
    return false;
}

void xrServer::Destroy(CSE_Abstract& entity, const bool for_good)
{
#ifdef DEBUG
    if (dbg_net_Draw_Flags.test(dbg_destroy))
        Msg("sv destroy object [%d] [%d]", entity.ID, Device.dwFrame);
#endif

    while (!entity.children.empty())
    {
        const u16 id = entity.children.front();
        if (CSE_Abstract* const child = ID_to_entity(id))
            Destroy(*child, for_good);
        else
            Msg("! [%s] lists a child [%d] that does not exist, skipped", entity.name_replace(), id);
        std::erase(entity.children, id); // one that is not the server's any more, or another's
    }

    const u16 id = entity.ID;
    const u16 parent = entity.ID_Parent;
    if (parent != 0xffff && Reject(parent, id))
        Tell(GameEvent{ GE_OWNERSHIP_REJECT, parent, GameEvent::Release{ id, true } });
    if (!entity.spawn_ticket)
        Tell(GameEvent{ GE_DESTROY, id });

    if (for_good && entity.m_bALifeControl && ai().get_alife() && ai().alife().objects().object(id, true))
        game->alife().release(&entity, false);

    CSE_Abstract* gone = &entity;
    entity_Destroy(gone);
}

void xrServer::ReadState(CSE_Abstract& entity, NET_Packet& P, const u32 size)
{
    const u32 start = P.r_tell();
    entity.UPDATE_Read(P);
    if (P.r_tell() - start == size)
        return;
    string16 clsid;
    CLSID2TEXT(entity.m_tClassID, clsid);
    xrDebug::Fatal(DEBUG_INFO, "UPDATE_Read of '%s' [%s][%u] reads %u bytes of a state of %u", clsid,
        entity.name_replace(), entity.ID, P.r_tell() - start, size);
}

void xrServer::Process_update(NET_Packet& P)
{
    while (!P.r_eof())
    {
        const u16 ID = P.r_u16();
        const u8 size = P.r_u8();

        if (CSE_Abstract* const entity = ID_to_entity(ID))
            ReadState(*entity, P, size);
        else
            P.r_advance(size);
    }
}

void xrServer::Process_save(NET_Packet& P)
{
    while (!P.r_eof())
    {
        const u16 ID = P.r_u16();
        const u16 size = P.r_u16();
        const u32 start = P.r_tell();

        // One that waits for its object keeps what it has: the object of that id is the one it had before.
        CSE_Abstract* E = ID_to_entity(ID);
        if (E && !E->spawn_ticket)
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
