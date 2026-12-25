////////////////////////////////////////////////////////////////////////////
//	Module 		: inventory_item_impl.h
//	Created 	: 18.08.2005
//  Modified 	: 18.08.2005
//	Author		: Dmitriy Iassenev
//	Description : inventory item implementation functions
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "item/Inventory.h"

inline CInventoryOwner* CInventoryItem::inventory_owner() const
{
    return m_pInventory ? m_pInventory->GetOwner() : nullptr;
}
