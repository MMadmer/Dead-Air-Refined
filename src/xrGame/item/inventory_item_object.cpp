////////////////////////////////////////////////////////////////////////////
//	Module 		: inventory_item_object.cpp
//	Created 	: 24.03.2003
//  Modified 	: 27.12.2004
//	Author		: Victor Reutsky, Yuri Dobronravin
//	Description : Inventory item object implementation
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "item/inventory_item_object.h"
#include "item/eatable_item.h"
#include "base/game_event.h"
#include "object/GameObject.h"
#include "base/Hit.h"
#include "item/inventory_item.h"
#include "object/PhysicsShellHolder.h"
#include "alife/xrServer_Object_Base.h"

template <typename Item>
IFactoryObject* ItemObject<Item>::_construct()
{
    Item::_construct();
    CPhysicItem::_construct();
    return this;
}

template <typename Item>
void ItemObject<Item>::Load(LPCSTR section)
{
    CPhysicItem::Load(section);
    Item::Load(section);
}

template <typename Item>
void ItemObject<Item>::reload(LPCSTR section)
{
    CPhysicItem::reload(section);
    Item::reload(section);
}

template <typename Item>
void ItemObject<Item>::reinit()
{
    Item::reinit();
    CPhysicItem::reinit();
}

template <typename Item>
bool ItemObject<Item>::net_Spawn(CSE_Abstract* DC)
{
    this->net_Spawn_install_upgrades(DC);
    const bool spawned = CPhysicItem::net_Spawn(DC);
    Item::net_Spawn(DC);
    return spawned;
}

template <typename Item>
void ItemObject<Item>::net_Destroy()
{
    Item::net_Destroy();
    CPhysicItem::net_Destroy();
}

template <typename Item>
void ItemObject<Item>::net_Export(NET_Packet& P)
{
    Item::net_Export(P);
}

template <typename Item>
LPCSTR ItemObject<Item>::visual_name(CSE_Abstract* server_entity)
{
    return Item::FirstModel(*server_entity, CPhysicItem::visual_name(server_entity));
}

template <typename Item>
void ItemObject<Item>::save(NET_Packet& output_packet)
{
    CPhysicItem::save(output_packet);
    Item::save(output_packet);
}

template <typename Item>
void ItemObject<Item>::load(IReader& input_packet)
{
    CPhysicItem::load(input_packet);
    Item::load(input_packet);
}

template <typename Item>
void ItemObject<Item>::OnH_B_Independent(bool just_before_destroy)
{
    Item::OnH_B_Independent(just_before_destroy);
    CPhysicItem::OnH_B_Independent(just_before_destroy);
}

// The body shows itself, and an item that is used up hides it again.
template <typename Item>
void ItemObject<Item>::OnH_A_Independent()
{
    CPhysicItem::OnH_A_Independent();
    Item::OnH_A_Independent();
}

template <typename Item>
void ItemObject<Item>::OnH_B_Chield()
{
    CPhysicItem::OnH_B_Chield();
    Item::OnH_B_Chield();
}

template <typename Item>
void ItemObject<Item>::OnH_A_Chield()
{
    CPhysicItem::OnH_A_Chield();
    Item::OnH_A_Chield();
}

template <typename Item>
void ItemObject<Item>::OnEvent(const GameEvent& event)
{
    CPhysicItem::OnEvent(event);
    Item::OnEvent(event);
}

template <typename Item>
void ItemObject<Item>::UpdateCL()
{
    CPhysicItem::UpdateCL();
    Item::UpdateCL();
}

template <typename Item>
void ItemObject<Item>::Hit(SHit* pHDS)
{
    CPhysicItem::Hit(pHDS);
    Item::Hit(pHDS);
}

template <typename Item>
void ItemObject<Item>::activate_physic_shell()
{
    Item::activate_physic_shell();
}

template <typename Item>
void ItemObject<Item>::on_activate_physic_shell()
{
    CPhysicItem::activate_physic_shell();
}

template <typename Item>
bool ItemObject<Item>::NeedToDestroyObject() const
{
    return Item::NeedToDestroyObject();
}

template <typename Item>
bool ItemObject<Item>::Useful() const
{
    return Item::Useful();
}

template class ItemObject<CInventoryItem>;
template class ItemObject<CEatableItem>;
