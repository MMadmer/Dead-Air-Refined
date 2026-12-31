////////////////////////////////////////////////////////////////////////////
//	Module 		: inventory_item_object.h
//	Created 	: 24.03.2003
//  Modified 	: 27.12.2004
//	Author		: Victor Reutsky, Yuri Dobronravin
//	Description : Inventory item object implementation
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "item/eatable_item.h"
#include "item/inventory_item.h"
#include "item/physic_item.h"

class CAttachableItem;
class CGameObject;
class CHudItem;
class CMissile;
class CPhysicsShellHolder;
class CSE_Abstract;
class CWeapon;
class CWeaponAmmo;
struct GameEvent;
struct SHit;

// An item that is an object of the level: what happens to it is told to the item and to its body, each in its turn.
template <typename Item>
class ItemObject : public Item, public CPhysicItem
{
public:
    IFactoryObject* _construct() override;

    CPhysicsShellHolder* cast_physics_shell_holder() override { return this; }
    CInventoryItem* cast_inventory_item() override { return this; }
    CAttachableItem* cast_attachable_item() override { return this; }
    CWeapon* cast_weapon() override { return nullptr; }
    CMissile* cast_missile() override { return nullptr; }
    CHudItem* cast_hud_item() override { return nullptr; }
    CWeaponAmmo* cast_weapon_ammo() override { return nullptr; }
    CGameObject* cast_game_object() override { return this; }

    void Load(LPCSTR section) override;
    void reload(LPCSTR section) override;
    void reinit() override;
    bool net_Spawn(CSE_Abstract* DC) override;
    void net_Destroy() override;
    void net_Export(NET_Packet& P) override;
    LPCSTR visual_name(CSE_Abstract* server_entity) override;
    bool net_SaveRelevant() override { return true; }
    void save(NET_Packet& output_packet) override;
    void load(IReader& input_packet) override;

    void OnH_B_Independent(bool just_before_destroy) override;
    void OnH_A_Independent() override;
    void OnH_B_Chield() override;
    void OnH_A_Chield() override;
    void OnEvent(const GameEvent& event) override;
    void UpdateCL() override;
    void Hit(SHit* pHDS) override;
    void activate_physic_shell() override;
    void on_activate_physic_shell() override;

    bool NeedToDestroyObject() const override;
    bool Useful() const override;
    u32 ef_weapon_type() const override { return 0; }

protected:
    bool use_parent_ai_locations() const override { return Item::use_parent_ai_locations(); }
};

extern template class ItemObject<CInventoryItem>;
extern template class ItemObject<CEatableItem>;

using CInventoryItemObject = ItemObject<CInventoryItem>;
using CEatableItemObject = ItemObject<CEatableItem>;
