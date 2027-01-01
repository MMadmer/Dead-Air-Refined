////////////////////////////////////////////////////////////////////////////
//	Module 		: eatable_item.cpp
//	Created 	: 24.03.2003
//  Modified 	: 29.01.2004
//	Author		: Yuri Dobronravin
//	Description : Eatable item
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "item/eatable_item.h"
#include "item/item_container.h"
#include "item/physic_item.h"
#include "object/entity_alive.h"
#include "object/EntityCondition.h"
#include "item/InventoryOwner.h"
#include "object/condition/Vitals.h"
#include "object/GameObject.h"
#include "alife/xrServer_Object_Base.h"

CEatableItem::CEatableItem() : m_fWeightEmpty(0)
{
    m_physic_item = nullptr;
    m_iMaxUses = 1;
    m_iRemainingUses = 1;
    m_bRemoveAfterUse = true;
}

CEatableItem::~CEatableItem() {}
IFactoryObject* CEatableItem::_construct()
{
    m_physic_item = smart_cast<CPhysicItem*>(this);
    return (inherited::_construct());
}

void CEatableItem::Load(LPCSTR section)
{
    inherited::Load(section);

    m_iRemainingUses = m_iMaxUses = READ_IF_EXISTS(pSettings, r_u8, section, "max_uses", 1);
    m_bRemoveAfterUse = READ_IF_EXISTS(pSettings, r_bool, section, "remove_after_use", true);

    m_fWeightEmpty = READ_IF_EXISTS(pSettings, r_float, section, "empty_weight", 0.0f);

    SyncUseCondition();
}

void CEatableItem::load(IReader& packet)
{
    inherited::load(packet);

    // Legacy Dead Air saves omit this byte for some spawned consumables.
    if (packet.elapsed())
        m_iRemainingUses = packet.r_u8();
}

void CEatableItem::save(NET_Packet& packet)
{
    inherited::save(packet);

    packet.w_u8(m_iRemainingUses);
}

bool CEatableItem::net_Spawn(CSE_Abstract* DC)
{
    if (!inherited::net_Spawn(DC))
        return FALSE;

    SaveComponents::attach(SaveComponents::Uses, object().ID(), object().cNameSect().c_str(), m_kept_uses);
    SyncUseCondition();

    return TRUE;
};

void CEatableItem::net_Destroy()
{
    SaveComponents::detach(m_kept_uses);
    inherited::net_Destroy();
}

bool CEatableItem::Useful() const
{
    if (!inherited::Useful())
        return false;

    //проверить не все ли еще съедено
    if (m_iRemainingUses == 0 && CanDelete())
        return false;

    return true;
}

void CEatableItem::OnH_A_Independent()
{
    inherited::OnH_A_Independent();
    if (!Useful())
    {
        object().setVisible(false);
        object().setEnabled(false);
        object().DestroyObject();
    }
}

void CEatableItem::OnH_B_Independent(bool just_before_destroy)
{
    if (!Useful())
    {
        object().setVisible(FALSE);
        object().setEnabled(FALSE);
        if (m_physic_item)
            m_physic_item->m_ready_to_destroy = true;
    }
    inherited::OnH_B_Independent(just_before_destroy);
}

bool CEatableItem::UseBy(CEntityAlive* entity_alive)
{
    SMedicineInfluenceValues V;
    V.Load(m_physic_item->cNameSect());

    CInventoryOwner* IO = smart_cast<CInventoryOwner*>(entity_alive);
    R_ASSERT(IO);
    R_ASSERT(item_container::carrier_of(*this) == IO->m_inventory);

    entity_alive->conditions().ApplyInfluence(V, m_physic_item->cNameSect());

    for (u8 i = 0; i < (u8)eBoostMaxCount; i++)
    {
        if (pSettings->line_exist(m_physic_item->cNameSect().c_str(), ef_boosters_section_names[i]))
        {
            SBooster B;
            B.Load(m_physic_item->cNameSect(), (EBoostParams)i);
            entity_alive->conditions().ApplyBooster(B, m_physic_item->cNameSect());
        }
    }

    // If uses 255, then skip the decrement for infinite usages
    if (m_iRemainingUses != u8(-1) && m_iRemainingUses > 0)
        ChangeUses(u8(m_iRemainingUses - 1));
    else
        SyncUseCondition();

    return true;
}

void CEatableItem::ChangeUses(const u8 left)
{
    m_iRemainingUses = left;
    SyncUseCondition();
    AmountChanged();
}

// The division used to be done in integers, so a partly used item read as worn out: its bar
// showed nothing and a trader refused it below buy_item_condition_factor.
void CEatableItem::SyncUseCondition()
{
    if (IsUsingCondition())
        SetCondition(m_iMaxUses > 0 ? float(m_iRemainingUses) / float(m_iMaxUses) : 0.0f);
}

float CEatableItem::OwnWeight() const
{
    const float full = inherited::OwnWeight();
    if (!IsUsingCondition())
        return full;

    const float net_weight = full - m_fWeightEmpty;
    const float use_weight = m_iMaxUses > 0 ? net_weight / m_iMaxUses : 0.f;
    return m_fWeightEmpty + m_iRemainingUses * use_weight;
}
