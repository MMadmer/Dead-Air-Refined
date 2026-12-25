#include "pch_script.h"
#include "item/PDA.h"
#include "xrPhysics/PhysicsShell.h"
#include "object/Entity.h"

#include "alife/xrServer_Objects_ALife_Items.h"
#include "object/Level.h"

#include "xrScriptEngine/script_engine.hpp"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "item/inventory_item.h"
#include "item/InventoryOwner.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"
#include "alife/xrServer_Object_Base.h"

CPda::CPda()
{
    m_idOriginalOwner = u16(-1);
    TurnOff();
}

CPda::~CPda() {}
bool CPda::net_Spawn(CSE_Abstract* DC)
{
    inherited::net_Spawn(DC);
    CSE_Abstract* abstract = (CSE_Abstract*)(DC);
    CSE_ALifeItemPDA* pda = smart_cast<CSE_ALifeItemPDA*>(abstract);
    R_ASSERT(pda);
    m_idOriginalOwner = pda->m_original_owner;
    m_SpecificChracterOwner = pda->m_specific_character;

    return (TRUE);
}

void CPda::net_Destroy()
{
    inherited::net_Destroy();
    TurnOff();
    feel_touch_clear();
    UpdateActiveContacts();
}

void CPda::Load(LPCSTR section)
{
    inherited::Load(section);

    m_fRadius = pSettings->r_float(section, "radius");
    m_functor_str = READ_IF_EXISTS(pSettings, r_string, section, "play_function", "");
}

void CPda::shedule_Update(u32 dt)
{
    inherited::shedule_Update(dt);

    if (!H_Parent())
        return;
    Position().set(H_Parent()->Position());

    if (IsOn() && Level().CurrentEntity() && Level().CurrentEntity()->ID() == H_Parent()->ID())
    {
        CEntityAlive* EA = smart_cast<CEntityAlive*>(H_Parent());
        if (!EA || !EA->g_Alive())
        {
            TurnOff();
            return;
        }

        feel_touch_update(Position(), m_fRadius);
        UpdateActiveContacts();
    }
}

void CPda::UpdateActiveContacts()
{
    m_active_contacts = 0;
    for (IGameObject* object : feel_touch)
    {
        CEntityAlive* pEA = smart_cast<CEntityAlive*>(object);
        if (!!pEA->g_Alive() && !pEA->cast_base_monster())
        {
            ++m_active_contacts;
        }
    }
}

void CPda::feel_touch_new(IGameObject* O)
{
    if (CInventoryOwner* pNewContactInvOwner = smart_cast<CInventoryOwner*>(O))
    {
        if (CInventoryOwner* pOwner = smart_cast<CInventoryOwner*>(H_Parent()))
            pOwner->NewPdaContact(pNewContactInvOwner);
    }
}

void CPda::feel_touch_delete(IGameObject* O)
{
    if (!H_Parent())
        return;
    if (CInventoryOwner* pLostContactInvOwner = smart_cast<CInventoryOwner*>(O))
    {
        if (CInventoryOwner* pOwner = smart_cast<CInventoryOwner*>(H_Parent()))
            pOwner->LostPdaContact(pLostContactInvOwner);
    }
}

bool CPda::feel_touch_contact(IGameObject* O)
{
    // Same story as CCustomZone::feel_touch_contact: the specialised cast pairs all
    // start from CGameObject, so going there once keeps the rest off dynamic_cast.
    CGameObject* object = smart_cast<CGameObject*>(O);
    if (!object)
        return false;

    CEntityAlive* entity_alive = smart_cast<CEntityAlive*>(object);

    if (entity_alive && entity_alive->cast_base_monster())
    {
        return true;
    }
    else if (CInventoryOwner* pInvOwner = smart_cast<CInventoryOwner*>(object))
    {
        if (this != pInvOwner->GetPDA())
            return entity_alive != nullptr;

        return false;
    }

    return false;
}

void CPda::OnH_A_Chield()
{
    VERIFY(IsOff());

    //включить PDA только если оно находится у первого владельца
    if (H_Parent()->ID() == m_idOriginalOwner)
    {
        TurnOn();
        if (m_sFullName.empty())
        {
            m_sFullName.assign(NameItem());
            m_sFullName += " ";
            m_sFullName += (smart_cast<CInventoryOwner*>(H_Parent()))->Name();
        }
    };
    inherited::OnH_A_Chield();
}

void CPda::OnH_B_Independent(bool just_before_destroy)
{
    // The contacts are its carrier's. Put in a box (the arena keeps a fighter's things in one), the
    // device kept the old list, and the first contact destroyed afterwards reported its loss to a
    // parent that owns no inventory - a crash after a kill at the arena. They are lost here, while
    // the carrier is still the parent, as if they had all walked out of range. A device about to be
    // destroyed tells nobody, as net_Destroy never did: the level may be going down around it.
    // (just_before_destroy is no such sign: a move to a box or a trade passes it too.)
    if (!GetTmpPreDestroy())
    {
        for (IGameObject* contact : feel_touch)
            feel_touch_delete(contact);
    }
    feel_touch_clear();
    m_active_contacts = 0;

    inherited::OnH_B_Independent(just_before_destroy);

    //выключить
    TurnOff();
}

CInventoryOwner* CPda::GetOriginalOwner()
{
    IGameObject* pObject = Level().Objects.net_Find(GetOriginalOwnerID());
    CInventoryOwner* pInvOwner = smart_cast<CInventoryOwner*>(pObject);

    return pInvOwner;
}

void CPda::save(NET_Packet& output_packet)
{
    inherited::save(output_packet);
    save_data(m_sFullName, output_packet);
}

void CPda::load(IReader& input_packet)
{
    inherited::load(input_packet);
    load_data(m_sFullName, input_packet);
}

IGameObject* CPda::GetOwnerObject() { return Level().Objects.net_Find(GetOriginalOwnerID()); }

void CPda::PlayScriptFunction()
{
    if (xr_strcmp(m_functor_str, ""))
    {
        luabind::functor<void> m_functor;
        R_ASSERT(GEnv.ScriptEngine->functor(m_functor_str.c_str(), m_functor));
        m_functor();
    }
}
