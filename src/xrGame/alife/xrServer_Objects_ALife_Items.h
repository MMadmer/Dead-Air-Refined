#pragma once

#include "xrPhysics/PHNetState.h"
#include "base/alife_space.h"
#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects_ALife.h"

////////////////////////////////////////////////////////////////////////////
//	Module 		: xrServer_Objects_ALife_Items.h
//	Created 	: 19.09.2002
//  Modified 	: 04.06.2003
//	Author		: Oles Shyshkovtsov, Alexander Maksimchuk, Victor Reutskiy and Dmitriy Iassenev
//	Description : Server objects items for ALife simulator
////////////////////////////////////////////////////////////////////////////

#ifndef xrServer_Objects_ALife_ItemsH
#define xrServer_Objects_ALife_ItemsH

#include "alife/xrServer_Objects_ALife.h"
#include "xrPhysics/PHSynchronize.h"
#include "base/inventory_space.h"

#include "base/character_info_defs.h"

class CSE_ALifeItemAmmo;

class CSE_ALifeInventoryItem
{
public:
    enum
    {
        inventory_item_state_enabled = u8(1) << 0,
        inventory_item_angular_null = u8(1) << 1,
        inventory_item_linear_null = u8(1) << 2,
    };

    struct mask_num_items
    {
        u8 num_items : 5;
        u8 mask : 3;

        // As it is sent.
        [[nodiscard]] u8 common() const { return std::bit_cast<u8>(*this); }
        [[nodiscard]] static mask_num_items of(u8 common) { return std::bit_cast<mask_num_items>(common); }
    };

private:
    static constexpr
    bool check_mask(const u8& mask, const u8& test)
    {
        return mask & test;
    }

public:
    float m_fCondition;
    float m_fMass;
    u32 m_dwCost;
    s32 m_iHealthValue;
    s32 m_iFoodValue;
    float m_fDeteriorationValue;
    CSE_ALifeObject* m_self;
    u32 m_last_update_time;
    xr_vector<shared_str> m_upgrades;
    // Where its object goes in the inventory of the one who holds it (SInvItemPlace::value) when it has no record of the
    // object itself to say it, 0 for anywhere. No save keeps it.
    u16 m_inventory_place{};

public:
    CSE_ALifeInventoryItem(LPCSTR caSection);
    virtual ~CSE_ALifeInventoryItem();
    // we need this to prevent virtual inheritance :-(
    virtual CSE_Abstract* base() = 0;
    virtual const CSE_Abstract* base() const = 0;
    virtual CSE_Abstract* init();
    virtual CSE_Abstract* cast_abstract() { return nullptr; };
    virtual CSE_ALifeInventoryItem* cast_inventory_item() { return this; };
    virtual BOOL Net_Relevant();

    bool has_upgrade(const shared_str& upgrade_id);
    void add_upgrade(const shared_str& upgrade_id);

private:
    bool prev_freezed;
    bool freezed;
    u32 m_freeze_time;

public:
    // end of the virtual inheritance dependant code

    IC bool attached() const { return (base()->ID_Parent < 0xffff); }
    virtual bool bfUseful();

    /////////// network ///////////////
    u8 m_u8NumItems;
    SPHNetState State;
    ///////////////////////////////////
    virtual void UPDATE_Read(NET_Packet& P);
    virtual void UPDATE_Write(NET_Packet& P);
    virtual void STATE_Read(NET_Packet& P, u16 size);
    virtual void STATE_Write(NET_Packet& P);

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

class CSE_ALifeItem : public CSE_ALifeDynamicObjectVisual, public CSE_ALifeInventoryItem
{
    using inherited1 = CSE_ALifeDynamicObjectVisual;
    using inherited2 = CSE_ALifeInventoryItem;

public:

    CSE_ALifeItem(LPCSTR caSection);
    virtual ~CSE_ALifeItem();
    virtual CSE_Abstract* base();
    virtual const CSE_Abstract* base() const;
    virtual CSE_Abstract* init();
    virtual CSE_Abstract* cast_abstract() { return this; };
    virtual CSE_ALifeInventoryItem* cast_inventory_item() { return this; };
    virtual BOOL Net_Relevant();
    virtual void UPDATE_Read(NET_Packet& P);
    virtual void UPDATE_Write(NET_Packet& P);
    virtual void STATE_Read(NET_Packet& P, u16 size);
    virtual void STATE_Write(NET_Packet& P);

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CSE_ALifeDynamicObjectVisual, CSE_ALifeInventoryItem);
};

class CSE_ALifeItemTorch : public CSE_ALifeItem
{
    using inherited = CSE_ALifeItem;

public:
    enum EStats
    {
        eTorchActive = (1 << 0),
        eNightVisionActive = (1 << 1),
        eAttached = (1 << 2)
    };
    bool m_active;
    bool m_nightvision_active;
    bool m_attached;
    CSE_ALifeItemTorch(LPCSTR caSection);
    virtual ~CSE_ALifeItemTorch();
    virtual BOOL Net_Relevant();
    virtual void UPDATE_Read(NET_Packet& P);
    virtual void UPDATE_Write(NET_Packet& P);
    virtual void STATE_Read(NET_Packet& P, u16 size);
    virtual void STATE_Write(NET_Packet& P);

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CSE_ALifeItem);
};

class CSE_ALifeItemAmmo : public CSE_ALifeItem
{
    using inherited = CSE_ALifeItem;

public:
    u16 a_elapsed;
    u16 m_boxSize;

    CSE_ALifeItemAmmo(LPCSTR caSection);
    virtual ~CSE_ALifeItemAmmo();
    virtual CSE_ALifeItemAmmo* cast_item_ammo() { return this; };
    virtual bool can_switch_online() const /* noexcept */;
    virtual bool can_switch_offline() const /* noexcept */;
    virtual void UPDATE_Read(NET_Packet& P);
    virtual void UPDATE_Write(NET_Packet& P);
    virtual void STATE_Read(NET_Packet& P, u16 size);
    virtual void STATE_Write(NET_Packet& P);

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CSE_ALifeItem);
};

class CSE_ALifeItemWeapon : public CSE_ALifeItem
{
    using inherited = CSE_ALifeItem;

public:
    using EWeaponAddonStatus = ALife::EWeaponAddonStatus;

    //текущее состояние аддонов
    enum EWeaponAddonState
    {
        eWeaponAddonScope = 0x01,
        eWeaponAddonGrenadeLauncher = 0x02,
        eWeaponAddonSilencer = 0x04,
        eWeaponAddonFlashlight = 0x08,
        eWeaponAddonLaser = 0x10
    };

    EWeaponAddonStatus m_scope_status;
    EWeaponAddonStatus m_silencer_status;
    EWeaponAddonStatus m_grenade_launcher_status;

    u32 timestamp;
    u8 wpn_flags;
    u8 wpn_state;
    u8 ammo_type;
    u16 a_current;
    u16 a_elapsed;
    u32 m_condition_type;
    // count of grenades to spawn in grenade launcher [ttcccccc]
    // WARNING! hight 2 bits (tt bits) indicate type of grenade, so maximum grenade count is 2^6 = 64
    struct grenade_count_t
    {
        u8 grenades_count : 6;
        u8 grenades_type : 2;
        u8 pack_to_byte() const { return (grenades_type << 6) | grenades_count; }
        void unpack_from_byte(u8 const b)
        {
            grenades_type = (b >> 6);
            grenades_count = b & 0x3f; // 111111
        }
    }; // struct grenade_count_t
    grenade_count_t a_elapsed_grenades;

    float m_fHitPower;
    ALife::EHitType m_tHitType;
    LPCSTR m_caAmmoSections;
    u32 m_dwAmmoAvailable;
    Flags8 m_addon_flags;
    u8 m_bZoom;
    u32 m_ef_main_weapon_type;
    u32 m_ef_weapon_type;

    CSE_ALifeItemWeapon(LPCSTR caSection);
    virtual ~CSE_ALifeItemWeapon();
    virtual u32 ef_main_weapon_type() const;
    virtual u32 ef_weapon_type() const;
    u16 get_ammo_elapsed();
    virtual void set_ammo_elapsed(u16 count);
    u16 get_ammo_magsize();
    void set_condition_type(u32 type) { m_condition_type = type; }
    u32 get_condition_type() { return m_condition_type; }
    Flags8& get_addon_flags() { return m_addon_flags; }
    void clone_addons(CSE_ALifeItemWeapon* parent);

    virtual BOOL Net_Relevant();

    virtual CSE_ALifeItemWeapon* cast_item_weapon() { return this; }
    virtual void UPDATE_Read(NET_Packet& P);
    virtual void UPDATE_Write(NET_Packet& P);
    virtual void STATE_Read(NET_Packet& P, u16 size);
    virtual void STATE_Write(NET_Packet& P);

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CSE_ALifeItem);
};

class CSE_ALifeItemWeaponMagazined : public CSE_ALifeItemWeapon
{
    using inherited = CSE_ALifeItemWeapon;

public:
    u8 m_u8CurFireMode;
    CSE_ALifeItemWeaponMagazined(LPCSTR caSection);
    virtual ~CSE_ALifeItemWeaponMagazined();

    virtual CSE_ALifeItemWeapon* cast_item_weapon() { return this; }
    virtual void UPDATE_Read(NET_Packet& P);
    virtual void UPDATE_Write(NET_Packet& P);
    virtual void STATE_Read(NET_Packet& P, u16 size);
    virtual void STATE_Write(NET_Packet& P);

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CSE_ALifeItemWeapon);
};

class CSE_ALifeItemWeaponMagazinedWGL : public CSE_ALifeItemWeaponMagazined
{
    using inherited = CSE_ALifeItemWeaponMagazined;

public:
    bool m_bGrenadeMode;
    CSE_ALifeItemWeaponMagazinedWGL(LPCSTR caSection);
    virtual ~CSE_ALifeItemWeaponMagazinedWGL();

    virtual CSE_ALifeItemWeapon* cast_item_weapon() { return this; }
    virtual void UPDATE_Read(NET_Packet& P);
    virtual void UPDATE_Write(NET_Packet& P);
    virtual void STATE_Read(NET_Packet& P, u16 size);
    virtual void STATE_Write(NET_Packet& P);

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CSE_ALifeItemWeaponMagazined);
};

class CSE_ALifeItemWeaponShotGun : public CSE_ALifeItemWeaponMagazined
{
    using inherited = CSE_ALifeItemWeaponMagazined;

public:
    // The kinds of the first rounds of the magazine, never of more than there are; the rest are of `ammo_type`.
    xr_vector<u8> m_AmmoIDs;
    CSE_ALifeItemWeaponShotGun(LPCSTR caSection);
    virtual ~CSE_ALifeItemWeaponShotGun();

    void set_ammo_elapsed(u16 count) override;
    CSE_ALifeItemWeapon* cast_item_weapon() override { return this; }
    void UPDATE_Read(NET_Packet& P) override;
    void UPDATE_Write(NET_Packet& P) override;
    void STATE_Read(NET_Packet& P, u16 size) override;
    void STATE_Write(NET_Packet& P) override;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CSE_ALifeItemWeapon);
};

class CSE_ALifeItemWeaponAutoShotGun : public CSE_ALifeItemWeaponShotGun
{
    using inherited = CSE_ALifeItemWeaponShotGun;

public:
    CSE_ALifeItemWeaponAutoShotGun(LPCSTR caSection);
    virtual ~CSE_ALifeItemWeaponAutoShotGun();

    virtual CSE_ALifeItemWeapon* cast_item_weapon() { return this; }
    virtual void UPDATE_Read(NET_Packet& P);
    virtual void UPDATE_Write(NET_Packet& P);
    virtual void STATE_Read(NET_Packet& P, u16 size);
    virtual void STATE_Write(NET_Packet& P);

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CSE_ALifeItemWeapon);
};

class CSE_ALifeItemDetector : public CSE_ALifeItem
{
    using inherited = CSE_ALifeItem;

public:
    u32 m_ef_detector_type;
    CSE_ALifeItemDetector(LPCSTR caSection);
    virtual ~CSE_ALifeItemDetector();
    virtual u32 ef_detector_type() const;
    virtual CSE_ALifeItemDetector* cast_item_detector() { return this; }
    virtual void UPDATE_Read(NET_Packet& P);
    virtual void UPDATE_Write(NET_Packet& P);
    virtual void STATE_Read(NET_Packet& P, u16 size);
    virtual void STATE_Write(NET_Packet& P);

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CSE_ALifeItem);
};

class CSE_ALifeItemArtefact : public CSE_ALifeItem
{
    using inherited = CSE_ALifeItem;

public:
    float m_fAnomalyValue;
    CSE_ALifeItemArtefact(LPCSTR caSection);
    virtual ~CSE_ALifeItemArtefact();
    virtual BOOL Net_Relevant();
    virtual void UPDATE_Read(NET_Packet& P);
    virtual void UPDATE_Write(NET_Packet& P);
    virtual void STATE_Read(NET_Packet& P, u16 size);
    virtual void STATE_Write(NET_Packet& P);

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CSE_ALifeItem);
};

class CSE_ALifeItemPDA : public CSE_ALifeItem
{
    using inherited = CSE_ALifeItem;

public:
    u16 m_original_owner{ 0xffff };
    shared_str m_specific_character{""};
    shared_str m_info_portion{""};

    CSE_ALifeItemPDA(LPCSTR caSection);
    virtual CSE_ALifeItemPDA* cast_item_pda() { return this; };
    virtual void UPDATE_Read(NET_Packet& P);
    virtual void UPDATE_Write(NET_Packet& P);
    virtual void STATE_Read(NET_Packet& P, u16 size);
    virtual void STATE_Write(NET_Packet& P);

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CSE_ALifeItem);
};

class CSE_ALifeItemDocument : public CSE_ALifeItem
{
    using inherited = CSE_ALifeItem;

public:
    shared_str m_wDoc{""};
    CSE_ALifeItemDocument(LPCSTR caSection);
    virtual void UPDATE_Read(NET_Packet& P);
    virtual void UPDATE_Write(NET_Packet& P);
    virtual void STATE_Read(NET_Packet& P, u16 size);
    virtual void STATE_Write(NET_Packet& P);

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CSE_ALifeItem);
};

class CSE_ALifeItemGrenade : public CSE_ALifeItem
{
    using inherited = CSE_ALifeItem;

public:
    u32 m_ef_weapon_type;
    CSE_ALifeItemGrenade(LPCSTR caSection);
    virtual ~CSE_ALifeItemGrenade();
    virtual u32 ef_weapon_type() const;
    virtual void UPDATE_Read(NET_Packet& P);
    virtual void UPDATE_Write(NET_Packet& P);
    virtual void STATE_Read(NET_Packet& P, u16 size);
    virtual void STATE_Write(NET_Packet& P);

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CSE_ALifeItem);
};

class CSE_ALifeItemExplosive : public CSE_ALifeItem
{
    using inherited = CSE_ALifeItem;

public:
    CSE_ALifeItemExplosive(LPCSTR caSection);
    virtual ~CSE_ALifeItemExplosive();
    virtual void UPDATE_Read(NET_Packet& P);
    virtual void UPDATE_Write(NET_Packet& P);
    virtual void STATE_Read(NET_Packet& P, u16 size);
    virtual void STATE_Write(NET_Packet& P);

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CSE_ALifeItem);
};

class CSE_ALifeItemBolt : public CSE_ALifeItem
{
    using inherited = CSE_ALifeItem;

public:
    u32 m_ef_weapon_type;
    CSE_ALifeItemBolt(LPCSTR caSection);
    virtual ~CSE_ALifeItemBolt();
    virtual bool can_save() const /* noexcept */;
    virtual bool used_ai_locations() const /* noexcept */;
    virtual u32 ef_weapon_type() const;
    virtual void UPDATE_Read(NET_Packet& P);
    virtual void UPDATE_Write(NET_Packet& P);
    virtual void STATE_Read(NET_Packet& P, u16 size);
    virtual void STATE_Write(NET_Packet& P);

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CSE_ALifeItem);
};

class CSE_ALifeItemCustomOutfit : public CSE_ALifeItem
{
    using inherited = CSE_ALifeItem;

public:
    u32 m_ef_equipment_type;
    CSE_ALifeItemCustomOutfit(LPCSTR caSection);
    virtual ~CSE_ALifeItemCustomOutfit();
    virtual u32 ef_equipment_type() const;
    virtual BOOL Net_Relevant();
    virtual void UPDATE_Read(NET_Packet& P);
    virtual void UPDATE_Write(NET_Packet& P);
    virtual void STATE_Read(NET_Packet& P, u16 size);
    virtual void STATE_Write(NET_Packet& P);

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CSE_ALifeItem);
};

class CSE_ALifeItemHelmet : public CSE_ALifeItem
{
    using inherited = CSE_ALifeItem;

public:
    CSE_ALifeItemHelmet(LPCSTR caSection);
    virtual ~CSE_ALifeItemHelmet();
    virtual BOOL Net_Relevant();
    virtual void UPDATE_Read(NET_Packet& P);
    virtual void UPDATE_Write(NET_Packet& P);
    virtual void STATE_Read(NET_Packet& P, u16 size);
    virtual void STATE_Write(NET_Packet& P);

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CSE_ALifeItem);
};

// The condition of an item as its object has it: the updates carry none, or the one of a weapon rounded to a byte.
void keep_condition(CSE_Abstract& entity, float condition);

#endif
