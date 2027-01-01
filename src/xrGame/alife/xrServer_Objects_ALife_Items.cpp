////////////////////////////////////////////////////////////////////////////
//	Module 		: xrServer_Objects_ALife_Items.cpp
//	Created 	: 19.09.2002
//  Modified 	: 04.06.2003
//	Author		: Oles Shyshkovtsov, Alexander Maksimchuk, Victor Reutskiy and Dmitriy Iassenev
//	Description : Server objects items for ALife simulator
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "alife/xrServer_Objects_ALife_Items.h"
#include "base/clsid_game.h"
#include "Common/object_broker.h"
#include "xrCore/Animation/Bone.hpp"
#include "xrCore/Tuning.h"
#include "alife/xrServer_Objects_Abstract.h"

namespace
{
// configs\engine\new_objects.ltx
struct NewItem
{
    u16 rounds;
    float artefact_value;

    void Read(const Tuning::Section& in)
    {
        in(rounds, "rounds");
        in(artefact_value, "artefact_value");
    }
};
const Tuning::Table<NewItem> g_new_item{"engine_new_item"};

// configs\engine\resting_things.ltx
struct RestingItem
{
    u32 told_for;
    s32 told_one_in;

    void Read(const Tuning::Section& in)
    {
        in(told_for, "told_for");
        in(told_one_in, "told_one_in", 1);
    }
};
const Tuning::Table<RestingItem> g_resting_item{"engine_resting_items"};
} // namespace

constexpr u32 weaponSidecarConditionSaveMask = (1u << 25) | (1u << 26);
static_assert((weaponSidecarConditionSaveMask & 0x78000000u) == 0);

////////////////////////////////////////////////////////////////////////////
// CSE_ALifeInventoryItem
////////////////////////////////////////////////////////////////////////////
CSE_ALifeInventoryItem::CSE_ALifeInventoryItem(LPCSTR caSection) : m_self(nullptr), prev_freezed(false), m_u8NumItems(0)
{
    //текущее состояние вещи
    m_fCondition = 1.0f;

    m_fMass = pSettings->r_float(caSection, "inv_weight");
    m_dwCost = pSettings->r_u32(caSection, "cost");

    if (pSettings->line_exist(caSection, "condition"))
        m_fCondition = pSettings->r_float(caSection, "condition");

    if (pSettings->line_exist(caSection, "health_value"))
        m_iHealthValue = pSettings->r_s32(caSection, "health_value");
    else
        m_iHealthValue = 0;

    if (pSettings->line_exist(caSection, "food_value"))
        m_iFoodValue = pSettings->r_s32(caSection, "food_value");
    else
        m_iFoodValue = 0;

    m_fDeteriorationValue = 0;

    m_last_update_time = 0;

    State.quaternion.x = 0.f;
    State.quaternion.y = 0.f;
    State.quaternion.z = 1.f;
    State.quaternion.w = 0.f;

    State.angular_vel.set(0.f, 0.f, 0.f);
    State.linear_vel.set(0.f, 0.f, 0.f);

    m_freeze_time = Device.dwTimeGlobal;

    freezed = false;
}

CSE_Abstract* CSE_ALifeInventoryItem::init()
{
    m_self = smart_cast<CSE_ALifeObject*>(this);
    R_ASSERT(m_self);
    return (base());
}

CSE_ALifeInventoryItem::~CSE_ALifeInventoryItem() {}
void CSE_ALifeInventoryItem::STATE_Write(NET_Packet& tNetPacket)
{
    tNetPacket.w_float(m_fCondition);
    save_data(m_upgrades, tNetPacket);
    State.position = base()->o_Position;
}

void CSE_ALifeInventoryItem::STATE_Read(NET_Packet& tNetPacket, u16 size)
{
    u16 m_wVersion = base()->m_wVersion;
    if (m_wVersion > 52)
        tNetPacket.r_float(m_fCondition);

    if (m_wVersion > 123)
    {
        load_data(m_upgrades, tNetPacket);
    }

    State.position = base()->o_Position;
}

// if TRUE, then object sends update packet
BOOL CSE_ALifeInventoryItem::Net_Relevant()
{
    if (base()->ID_Parent != u16(-1))
        return FALSE;

    if (!freezed)
        return TRUE;

    if (Device.dwTimeGlobal >= (m_freeze_time + g_resting_item->told_for))
        return FALSE;

    if (!prev_freezed)
    {
        prev_freezed = true; // i.e. freezed
        return TRUE;
    }

    if (Random.randI(g_resting_item->told_one_in))
        return FALSE;

    return TRUE;
}

void CSE_ALifeInventoryItem::UPDATE_Write(NET_Packet& tNetPacket)
{
    if (!m_u8NumItems)
    {
        tNetPacket.w_u8(0);
        return;
    }

    mask_num_items num_items;
    num_items.mask = 0;
    num_items.num_items = m_u8NumItems;

    R_ASSERT2(num_items.num_items < (u8(1) << 5), make_string("%d", num_items.num_items));

    if (State.enabled)
        num_items.mask |= inventory_item_state_enabled;
    if (fis_zero(State.angular_vel.square_magnitude()))
        num_items.mask |= inventory_item_angular_null;
    if (fis_zero(State.linear_vel.square_magnitude()))
        num_items.mask |= inventory_item_linear_null;
    // if (anim_use)										num_items.mask |= animated;

    tNetPacket.w_u8(num_items.common());

    {
        tNetPacket.w_vec3(State.force);
        tNetPacket.w_vec3(State.torque);

        tNetPacket.w_vec3(State.position);

        tNetPacket.w_float(State.quaternion.x);
        tNetPacket.w_float(State.quaternion.y);
        tNetPacket.w_float(State.quaternion.z);
        tNetPacket.w_float(State.quaternion.w);

        if (!check_mask(num_items.mask, inventory_item_angular_null))
        {
            tNetPacket.w_float(State.angular_vel.x);
            tNetPacket.w_float(State.angular_vel.y);
            tNetPacket.w_float(State.angular_vel.z);
        }

        if (!check_mask(num_items.mask, inventory_item_linear_null))
        {
            tNetPacket.w_float(State.linear_vel.x);
            tNetPacket.w_float(State.linear_vel.y);
            tNetPacket.w_float(State.linear_vel.z);
        }
    }
    tNetPacket.w_u8(1); // not freezed - doesn't mean anything...
};

void CSE_ALifeInventoryItem::UPDATE_Read(NET_Packet& tNetPacket)
{
    tNetPacket.r_u8(m_u8NumItems);
    if (!m_u8NumItems)
    {
        return;
    }

    const mask_num_items num_items = mask_num_items::of(m_u8NumItems);
    m_u8NumItems = num_items.num_items;

    R_ASSERT2(m_u8NumItems < (u8(1) << 5), make_string("%d", m_u8NumItems));

    const u16 m_wVersion = base()->m_wVersion;
    {
        if (m_wVersion >= 122) // Xottab_DUTY: not sure, 121 or even 119 may be correct
        {
            tNetPacket.r_vec3(State.force);
            tNetPacket.r_vec3(State.torque);
        }
        else
        {
            State.force.set(0.f, 0.f, 0.f);
            State.torque.set(0.f, 0.f, 0.f);
        }

        tNetPacket.r_vec3(State.position);
        base()->o_Position.set(State.position); // this is very important because many functions use this o_Position..

        if (m_wVersion >= 122) // Xottab_DUTY: not sure, 121 or even 119 may be correct too
        {
            tNetPacket.r_float(State.quaternion.x);
            tNetPacket.r_float(State.quaternion.y);
            tNetPacket.r_float(State.quaternion.z);
            tNetPacket.r_float(State.quaternion.w);
        }
        else
        {
            tNetPacket.r_float_q8(State.quaternion.x, 0.f, 1.f);
            tNetPacket.r_float_q8(State.quaternion.y, 0.f, 1.f);
            tNetPacket.r_float_q8(State.quaternion.z, 0.f, 1.f);
            tNetPacket.r_float_q8(State.quaternion.w, 0.f, 1.f);
        }

        State.enabled = check_mask(num_items.mask, inventory_item_state_enabled);

        if (!check_mask(num_items.mask, inventory_item_angular_null))
        {
            if (m_wVersion >= 122) // Xottab_DUTY: not sure, 121 or even 119 may be correct too
            {
                tNetPacket.r_float(State.angular_vel.x);
                tNetPacket.r_float(State.angular_vel.y);
                tNetPacket.r_float(State.angular_vel.z);
            }
            else
            {
                tNetPacket.r_float_q8(State.angular_vel.x, 0.f, 10 * PI_MUL_2);
                tNetPacket.r_float_q8(State.angular_vel.y, 0.f, 10 * PI_MUL_2);
                tNetPacket.r_float_q8(State.angular_vel.z, 0.f, 10 * PI_MUL_2);
            }
        }
        else
            State.angular_vel.set(0.f, 0.f, 0.f);

        if (!check_mask(num_items.mask, inventory_item_linear_null))
        {
            if (m_wVersion >= 122) // Xottab_DUTY: not sure, 121 or even 119 may be correct too
            {
                tNetPacket.r_float(State.linear_vel.x);
                tNetPacket.r_float(State.linear_vel.y);
                tNetPacket.r_float(State.linear_vel.z);
            }
            else
            {
                tNetPacket.r_float_q8(State.linear_vel.x, -32.f, 32.f);
                tNetPacket.r_float_q8(State.linear_vel.y, -32.f, 32.f);
                tNetPacket.r_float_q8(State.linear_vel.z, -32.f, 32.f);
            }
        }
        else
            State.linear_vel.set(0.f, 0.f, 0.f);

    }
    prev_freezed = freezed;
    if (tNetPacket.r_eof() || m_wVersion < 122) // in case spawn + update
    {
        freezed = false;
        return;
    }
    if (tNetPacket.r_u8())
    {
        freezed = false;
    }
    else
    {
        if (!freezed)
            m_freeze_time = Device.dwTimeGlobal;
        freezed = true;
    }
};

bool CSE_ALifeInventoryItem::bfUseful() { return (true); }
bool CSE_ALifeInventoryItem::has_upgrade(const shared_str& upgrade_id)
{
    return (std::find(m_upgrades.begin(), m_upgrades.end(), upgrade_id) != m_upgrades.end());
}

void CSE_ALifeInventoryItem::add_upgrade(const shared_str& upgrade_id)
{
    if (!has_upgrade(upgrade_id))
    {
        m_upgrades.push_back(upgrade_id);
        return;
    }
    FATAL(make_string("Can`t add existent upgrade (%s)!", upgrade_id.c_str()).c_str());
}

////////////////////////////////////////////////////////////////////////////
// CSE_ALifeItem
////////////////////////////////////////////////////////////////////////////
CSE_ALifeItem::CSE_ALifeItem(LPCSTR caSection)
    : CSE_ALifeDynamicObjectVisual(caSection), CSE_ALifeInventoryItem(caSection)
{
}

CSE_ALifeItem::~CSE_ALifeItem() {}
CSE_Abstract* CSE_ALifeItem::init()
{
    inherited1::init();
    inherited2::init();
    return (base());
}

CSE_Abstract* CSE_ALifeItem::base() { return (inherited1::base()); }
const CSE_Abstract* CSE_ALifeItem::base() const { return (inherited1::base()); }
void CSE_ALifeItem::STATE_Write(NET_Packet& tNetPacket)
{
    inherited1::STATE_Write(tNetPacket);
    inherited2::STATE_Write(tNetPacket);
}

void CSE_ALifeItem::STATE_Read(NET_Packet& tNetPacket, u16 size)
{
    inherited1::STATE_Read(tNetPacket, size);
    if ((m_tClassID == CLSID_OBJECT_W_BINOCULAR) && (m_wVersion < 37))
    {
        tNetPacket.r_u16();
        tNetPacket.r_u16();
        tNetPacket.r_u8();
    }
    inherited2::STATE_Read(tNetPacket, size);
}

void CSE_ALifeItem::UPDATE_Write(NET_Packet& tNetPacket)
{
    inherited1::UPDATE_Write(tNetPacket);
    inherited2::UPDATE_Write(tNetPacket);

    m_last_update_time = Device.dwTimeGlobal;
};

void CSE_ALifeItem::UPDATE_Read(NET_Packet& tNetPacket)
{
    inherited1::UPDATE_Read(tNetPacket);
    inherited2::UPDATE_Read(tNetPacket);

};

BOOL CSE_ALifeItem::Net_Relevant()
{
    if (inherited1::Net_Relevant())
        return (TRUE);

    if (inherited2::Net_Relevant())
        return (TRUE);

    if (attached())
        return (FALSE);

    if (!fis_zero(State.linear_vel.square_magnitude(), EPS_L))
        return (TRUE);

    return (FALSE);
}

////////////////////////////////////////////////////////////////////////////
// CSE_ALifeItemTorch
////////////////////////////////////////////////////////////////////////////
CSE_ALifeItemTorch::CSE_ALifeItemTorch(LPCSTR caSection) : CSE_ALifeItem(caSection)
{
    m_active = false;
    m_nightvision_active = false;
    m_attached = false;
}

CSE_ALifeItemTorch::~CSE_ALifeItemTorch() {}
BOOL CSE_ALifeItemTorch::Net_Relevant()
{
    if (m_attached)
        return true;
    return inherited::Net_Relevant();
}

void CSE_ALifeItemTorch::STATE_Read(NET_Packet& tNetPacket, u16 size)
{
    if (m_wVersion > 20)
        inherited::STATE_Read(tNetPacket, size);
}

void CSE_ALifeItemTorch::STATE_Write(NET_Packet& tNetPacket) { inherited::STATE_Write(tNetPacket); }
void CSE_ALifeItemTorch::UPDATE_Read(NET_Packet& tNetPacket)
{
    inherited::UPDATE_Read(tNetPacket);

    u8 F = tNetPacket.r_u8();
    m_active = !!(F & eTorchActive);
    m_nightvision_active = !!(F & eNightVisionActive);
    m_attached = !!(F & eAttached);
}

void CSE_ALifeItemTorch::UPDATE_Write(NET_Packet& tNetPacket)
{
    inherited::UPDATE_Write(tNetPacket);

    u8 F = 0;
    F |= (m_active ? eTorchActive : 0);
    F |= (m_nightvision_active ? eNightVisionActive : 0);
    F |= (m_attached ? eAttached : 0);
    tNetPacket.w_u8(F);
}

////////////////////////////////////////////////////////////////////////////
// CSE_ALifeItemWeapon
////////////////////////////////////////////////////////////////////////////
CSE_ALifeItemWeapon::CSE_ALifeItemWeapon(LPCSTR caSection) : CSE_ALifeItem(caSection)
{
    a_current = g_new_item->rounds;
    a_elapsed = 0;
    m_condition_type = 0;
    a_elapsed_grenades.grenades_count = 0;
    a_elapsed_grenades.grenades_type = 0;

    wpn_flags = 0;
    wpn_state = 0;
    ammo_type = 0;
    m_bZoom = 0;

    m_fHitPower = pSettings->r_float(caSection, "hit_power");
    m_tHitType = ALife::g_tfString2HitType(pSettings->r_string(caSection, "hit_type"));
    m_caAmmoSections = pSettings->r_string(caSection, "ammo_class");
    if (pSettings->section_exist(caSection) && pSettings->line_exist(caSection, "visual"))
        set_visual(pSettings->r_string(caSection, "visual"));

    m_addon_flags.zero();

    m_scope_status = (EWeaponAddonStatus)pSettings->r_s32(s_name, "scope_status");
    m_silencer_status = (EWeaponAddonStatus)pSettings->r_s32(s_name, "silencer_status");
    m_grenade_launcher_status = (EWeaponAddonStatus)pSettings->r_s32(s_name, "grenade_launcher_status");
    m_ef_main_weapon_type = READ_IF_EXISTS(pSettings, r_u32, caSection, "ef_main_weapon_type", u32(-1));
    m_ef_weapon_type = READ_IF_EXISTS(pSettings, r_u32, caSection, "ef_weapon_type", u32(-1));
}

CSE_ALifeItemWeapon::~CSE_ALifeItemWeapon() {}
u32 CSE_ALifeItemWeapon::ef_main_weapon_type() const
{
    VERIFY(m_ef_main_weapon_type != u32(-1));
    return (m_ef_main_weapon_type);
}

u32 CSE_ALifeItemWeapon::ef_weapon_type() const
{
    VERIFY(m_ef_weapon_type != u32(-1));
    return (m_ef_weapon_type);
}

void CSE_ALifeItemWeapon::UPDATE_Read(NET_Packet& tNetPacket)
{
    inherited::UPDATE_Read(tNetPacket);

    tNetPacket.r_float_q8(m_fCondition, 0.0f, 1.0f);
    tNetPacket.r_u8(wpn_flags);
    tNetPacket.r_u16(a_elapsed);
    tNetPacket.r_u8(m_addon_flags.flags);
    tNetPacket.r_u8(ammo_type);
    tNetPacket.r_u8(wpn_state);
    tNetPacket.r_u8(m_bZoom);
    tNetPacket.r_u32(m_condition_type);
}

void CSE_ALifeItemWeapon::clone_addons(CSE_ALifeItemWeapon* parent) { m_addon_flags = parent->m_addon_flags; }
void CSE_ALifeItemWeapon::UPDATE_Write(NET_Packet& tNetPacket)
{
    inherited::UPDATE_Write(tNetPacket);

    tNetPacket.w_float_q8(m_fCondition, 0.0f, 1.0f);
    tNetPacket.w_u8(wpn_flags);
    tNetPacket.w_u16(a_elapsed);
    tNetPacket.w_u8(m_addon_flags.get());
    tNetPacket.w_u8(ammo_type);
    tNetPacket.w_u8(wpn_state);
    tNetPacket.w_u8(m_bZoom);
    // The original 0.98b field only: the chamber and magazine state bits are this build's own
    // and travel in the sidecar. Unmasked they reached the .scop update stream, and the original
    // game listed them as the placeholder faults "26" and "27".
    tNetPacket.w_u32(m_condition_type & ~weaponSidecarConditionSaveMask);
}

void CSE_ALifeItemWeapon::STATE_Read(NET_Packet& tNetPacket, u16 size)
{
    // Bound optional weapon fields to this object's state chunk so legacy stashes can omit the tail safely.
    const bool has_packet_bounds = size >= sizeof(u16);
    const u32 state_start = tNetPacket.r_tell();
    const u32 state_size = has_packet_bounds ? _min(u32(size - sizeof(u16)), tNetPacket.r_elapsed()) : 0;
    const u32 state_end = state_start + state_size;

    inherited::STATE_Read(tNetPacket, size);

    const auto can_read = [&](u32 bytes)
    {
        if (!has_packet_bounds)
            return true;

        const u32 position = tNetPacket.r_tell();
        return position <= state_end && bytes <= state_end - position;
    };

    constexpr u32 base_weapon_state_size = sizeof(u16) * 2 + sizeof(u8);
    if (!can_read(base_weapon_state_size))
    {
        Msg("! Weapon '%s' has no saved weapon state; using configured defaults", s_name.c_str());
        return;
    }

    tNetPacket.r_u16(a_current);
    tNetPacket.r_u16(a_elapsed);
    tNetPacket.r_u8(wpn_state);

    if (m_wVersion > 40)
    {
        if (!can_read(sizeof(u8)))
            return;
        tNetPacket.r_u8(m_addon_flags.flags);
    }

    if (m_wVersion > 46)
    {
        if (!can_read(sizeof(u8)))
            return;
        tNetPacket.r_u8(ammo_type);
    }

    if (m_wVersion > 122)
    {
        if (!can_read(sizeof(u8)))
            return;
        a_elapsed_grenades.unpack_from_byte(tNetPacket.r_u8());

        if (!can_read(sizeof(u32)))
            return;
        tNetPacket.r_u32(m_condition_type);
        m_condition_type &= ~weaponSidecarConditionSaveMask;
    }
}

void CSE_ALifeItemWeapon::STATE_Write(NET_Packet& tNetPacket)
{
    inherited::STATE_Write(tNetPacket);
    tNetPacket.w_u16(a_current);
    tNetPacket.w_u16(a_elapsed);
    tNetPacket.w_u8(wpn_state);
    tNetPacket.w_u8(m_addon_flags.get());
    tNetPacket.w_u8(ammo_type);
    tNetPacket.w_u8(a_elapsed_grenades.pack_to_byte());
    tNetPacket.w_u32(m_condition_type & ~weaponSidecarConditionSaveMask);
}

u16 CSE_ALifeItemWeapon::get_ammo_elapsed() { return ((u16)a_elapsed); }
void CSE_ALifeItemWeapon::set_ammo_elapsed(u16 count) { a_elapsed = count; }
u16 CSE_ALifeItemWeapon::get_ammo_magsize()
{
    if (pSettings->line_exist(s_name, "ammo_mag_size"))
        return (pSettings->r_u16(s_name, "ammo_mag_size"));
    else
        return 0;
}

BOOL CSE_ALifeItemWeapon::Net_Relevant()
{
    if (wpn_flags == 1)
        return TRUE;

    return inherited::Net_Relevant();
}

////////////////////////////////////////////////////////////////////////////
// CSE_ALifeItemWeaponShotGun
////////////////////////////////////////////////////////////////////////////
CSE_ALifeItemWeaponShotGun::CSE_ALifeItemWeaponShotGun(LPCSTR caSection) : CSE_ALifeItemWeaponMagazined(caSection)
{
    m_AmmoIDs.clear();
}

CSE_ALifeItemWeaponShotGun::~CSE_ALifeItemWeaponShotGun() {}
void CSE_ALifeItemWeaponShotGun::set_ammo_elapsed(const u16 count)
{
    inherited::set_ammo_elapsed(count);
    if (m_AmmoIDs.size() > count)
        m_AmmoIDs.resize(count);
}

void CSE_ALifeItemWeaponShotGun::UPDATE_Read(NET_Packet& P)
{
    inherited::UPDATE_Read(P);

    m_AmmoIDs.clear();
    u8 AmmoCount = P.r_u8();
    const u32 magazineSize = pSettings->read_if_exists<u32>(s_name, "ammo_mag_size", 0);
    m_AmmoIDs.reserve(std::min<u32>(AmmoCount, magazineSize));
    for (u8 i = 0; i < AmmoCount; i++)
    {
        const u8 ammoType = P.r_u8();
        if (i < magazineSize)
            m_AmmoIDs.push_back(ammoType);
    }

    if (AmmoCount > magazineSize)
        Msg("! Shotgun server entity '%s' rejected %u excess cartridge ids", s_name.c_str(), AmmoCount - magazineSize);
    // A save in which a script had changed the count alone.
    set_ammo_elapsed(a_elapsed);
}
void CSE_ALifeItemWeaponShotGun::UPDATE_Write(NET_Packet& P)
{
    inherited::UPDATE_Write(P);

    R_ASSERT2(m_AmmoIDs.size() <= std::numeric_limits<u8>::max(), "Shotgun cartridge id list exceeds packet format");
    P.w_u8(u8(m_AmmoIDs.size()));
    for (u32 i = 0; i < m_AmmoIDs.size(); i++)
    {
        P.w_u8(u8(m_AmmoIDs[i]));
    }
}
void CSE_ALifeItemWeaponShotGun::STATE_Read(NET_Packet& P, u16 size) { inherited::STATE_Read(P, size); }
void CSE_ALifeItemWeaponShotGun::STATE_Write(NET_Packet& P) { inherited::STATE_Write(P); }
////////////////////////////////////////////////////////////////////////////
// CSE_ALifeItemWeaponAutoShotGun
////////////////////////////////////////////////////////////////////////////
CSE_ALifeItemWeaponAutoShotGun::CSE_ALifeItemWeaponAutoShotGun(LPCSTR caSection) : CSE_ALifeItemWeaponShotGun(caSection)
{
}

CSE_ALifeItemWeaponAutoShotGun::~CSE_ALifeItemWeaponAutoShotGun() {}
void CSE_ALifeItemWeaponAutoShotGun::UPDATE_Read(NET_Packet& P) { inherited::UPDATE_Read(P); }
void CSE_ALifeItemWeaponAutoShotGun::UPDATE_Write(NET_Packet& P) { inherited::UPDATE_Write(P); }
void CSE_ALifeItemWeaponAutoShotGun::STATE_Read(NET_Packet& P, u16 size) { inherited::STATE_Read(P, size); }
void CSE_ALifeItemWeaponAutoShotGun::STATE_Write(NET_Packet& P) { inherited::STATE_Write(P); }
////////////////////////////////////////////////////////////////////////////
// CSE_ALifeItemWeaponMagazined
////////////////////////////////////////////////////////////////////////////
CSE_ALifeItemWeaponMagazined::CSE_ALifeItemWeaponMagazined(LPCSTR caSection) : CSE_ALifeItemWeapon(caSection)
{
    m_u8CurFireMode = 0;
}

CSE_ALifeItemWeaponMagazined::~CSE_ALifeItemWeaponMagazined() {}
void CSE_ALifeItemWeaponMagazined::UPDATE_Read(NET_Packet& P)
{
    inherited::UPDATE_Read(P);

    m_u8CurFireMode = P.r_u8();
}
void CSE_ALifeItemWeaponMagazined::UPDATE_Write(NET_Packet& P)
{
    inherited::UPDATE_Write(P);

    P.w_u8(m_u8CurFireMode);
}
void CSE_ALifeItemWeaponMagazined::STATE_Read(NET_Packet& P, u16 size) { inherited::STATE_Read(P, size); }
void CSE_ALifeItemWeaponMagazined::STATE_Write(NET_Packet& P) { inherited::STATE_Write(P); }

////////////////////////////////////////////////////////////////////////////
// CSE_ALifeItemWeaponMagazinedWGL
////////////////////////////////////////////////////////////////////////////
CSE_ALifeItemWeaponMagazinedWGL::CSE_ALifeItemWeaponMagazinedWGL(LPCSTR caSection)
    : CSE_ALifeItemWeaponMagazined(caSection)
{
    m_bGrenadeMode = false;
}

CSE_ALifeItemWeaponMagazinedWGL::~CSE_ALifeItemWeaponMagazinedWGL() {}
void CSE_ALifeItemWeaponMagazinedWGL::UPDATE_Read(NET_Packet& P)
{
    m_bGrenadeMode = !!P.r_u8();
    inherited::UPDATE_Read(P);
}
void CSE_ALifeItemWeaponMagazinedWGL::UPDATE_Write(NET_Packet& P)
{
    P.w_u8(m_bGrenadeMode ? 1 : 0);
    inherited::UPDATE_Write(P);
}
void CSE_ALifeItemWeaponMagazinedWGL::STATE_Read(NET_Packet& P, u16 size) { inherited::STATE_Read(P, size); }
void CSE_ALifeItemWeaponMagazinedWGL::STATE_Write(NET_Packet& P) { inherited::STATE_Write(P); }

////////////////////////////////////////////////////////////////////////////
// CSE_ALifeItemAmmo
////////////////////////////////////////////////////////////////////////////
CSE_ALifeItemAmmo::CSE_ALifeItemAmmo(LPCSTR caSection) : CSE_ALifeItem(caSection)
{
    m_boxSize = static_cast<u16>(pSettings->r_s32(caSection, "box_size"));
    a_elapsed = static_cast<u16>(std::clamp(
        pSettings->read_if_exists<s32>(caSection, "box_current", m_boxSize), 0, static_cast<s32>(m_boxSize)));
    if (pSettings->section_exist(caSection) && pSettings->line_exist(caSection, "visual"))
        set_visual(pSettings->r_string(caSection, "visual"));
}

CSE_ALifeItemAmmo::~CSE_ALifeItemAmmo() {}
void CSE_ALifeItemAmmo::STATE_Read(NET_Packet& tNetPacket, u16 size)
{
    inherited::STATE_Read(tNetPacket, size);
    tNetPacket.r_u16(a_elapsed);
}

void CSE_ALifeItemAmmo::STATE_Write(NET_Packet& tNetPacket)
{
    inherited::STATE_Write(tNetPacket);
    tNetPacket.w_u16(a_elapsed);
}

void CSE_ALifeItemAmmo::UPDATE_Read(NET_Packet& tNetPacket)
{
    inherited::UPDATE_Read(tNetPacket);

    tNetPacket.r_u16(a_elapsed);
}

void CSE_ALifeItemAmmo::UPDATE_Write(NET_Packet& tNetPacket)
{
    inherited::UPDATE_Write(tNetPacket);

    tNetPacket.w_u16(a_elapsed);
}

bool CSE_ALifeItemAmmo::can_switch_online() const /* noexcept */ { return inherited::can_switch_online(); }
bool CSE_ALifeItemAmmo::can_switch_offline() const /* noexcept */
{
    return inherited::can_switch_offline();
}
////////////////////////////////////////////////////////////////////////////
// CSE_ALifeItemDetector
////////////////////////////////////////////////////////////////////////////
CSE_ALifeItemDetector::CSE_ALifeItemDetector(LPCSTR caSection) : CSE_ALifeItem(caSection)
{
    m_ef_detector_type = pSettings->r_u32(caSection, "ef_detector_type");
}

CSE_ALifeItemDetector::~CSE_ALifeItemDetector() {}
u32 CSE_ALifeItemDetector::ef_detector_type() const { return (m_ef_detector_type); }
void CSE_ALifeItemDetector::STATE_Read(NET_Packet& tNetPacket, u16 size)
{
    if (m_wVersion > 20)
        inherited::STATE_Read(tNetPacket, size);
}

void CSE_ALifeItemDetector::STATE_Write(NET_Packet& tNetPacket) { inherited::STATE_Write(tNetPacket); }
void CSE_ALifeItemDetector::UPDATE_Read(NET_Packet& tNetPacket) { inherited::UPDATE_Read(tNetPacket); }
void CSE_ALifeItemDetector::UPDATE_Write(NET_Packet& tNetPacket) { inherited::UPDATE_Write(tNetPacket); }

void keep_condition(CSE_Abstract& entity, const float condition)
{
    if (auto* const item = smart_cast<CSE_ALifeInventoryItem*>(&entity))
        item->m_fCondition = condition;
}

////////////////////////////////////////////////////////////////////////////
// CSE_ALifeItemDetector
////////////////////////////////////////////////////////////////////////////
CSE_ALifeItemArtefact::CSE_ALifeItemArtefact(LPCSTR caSection) : CSE_ALifeItem(caSection)
{
    m_fAnomalyValue = g_new_item->artefact_value;
}

CSE_ALifeItemArtefact::~CSE_ALifeItemArtefact() {}
void CSE_ALifeItemArtefact::STATE_Read(NET_Packet& tNetPacket, u16 size) { inherited::STATE_Read(tNetPacket, size); }
void CSE_ALifeItemArtefact::STATE_Write(NET_Packet& tNetPacket) { inherited::STATE_Write(tNetPacket); }
void CSE_ALifeItemArtefact::UPDATE_Read(NET_Packet& tNetPacket) { inherited::UPDATE_Read(tNetPacket); }
void CSE_ALifeItemArtefact::UPDATE_Write(NET_Packet& tNetPacket) { inherited::UPDATE_Write(tNetPacket); }

BOOL CSE_ALifeItemArtefact::Net_Relevant()
{
    if (base()->ID_Parent == u16(-1))
        return TRUE;

    return FALSE;
}

////////////////////////////////////////////////////////////////////////////
// CSE_ALifeItemPDA
////////////////////////////////////////////////////////////////////////////
CSE_ALifeItemPDA::CSE_ALifeItemPDA(LPCSTR caSection) : CSE_ALifeItem(caSection)
{
}

void CSE_ALifeItemPDA::STATE_Read(NET_Packet& tNetPacket, u16 size)
{
    inherited::STATE_Read(tNetPacket, size);
    if (m_wVersion > 58)
        tNetPacket.r_u16(m_original_owner);

    if (m_wVersion >= 98)
    {
        tNetPacket.r_stringZ(m_specific_character);
        tNetPacket.r_stringZ(m_info_portion);
    }
    else if (m_wVersion > 89)
    {
        int tmp, tmp2;
        tNetPacket.r(&tmp, sizeof(int));
        tNetPacket.r(&tmp2, sizeof(int));
        m_info_portion = "";
        m_specific_character = "";
    }
}

void CSE_ALifeItemPDA::STATE_Write(NET_Packet& tNetPacket)
{
    inherited::STATE_Write(tNetPacket);
    tNetPacket.w_u16(m_original_owner);
    tNetPacket.w_stringZ(m_specific_character);
    tNetPacket.w_stringZ(m_info_portion);
}

void CSE_ALifeItemPDA::UPDATE_Read(NET_Packet& tNetPacket) { inherited::UPDATE_Read(tNetPacket); }
void CSE_ALifeItemPDA::UPDATE_Write(NET_Packet& tNetPacket) { inherited::UPDATE_Write(tNetPacket); }

////////////////////////////////////////////////////////////////////////////
// CSE_ALifeItemDocument
////////////////////////////////////////////////////////////////////////////
CSE_ALifeItemDocument::CSE_ALifeItemDocument(pcstr caSection) : CSE_ALifeItem(caSection) {}
void CSE_ALifeItemDocument::STATE_Read(NET_Packet& tNetPacket, u16 size)
{
    inherited::STATE_Read(tNetPacket, size);

    if (m_wVersion < 98)
    {
        u16 tmp;
        tNetPacket.r_u16(tmp);
        m_wDoc = "";
    }
    else
        tNetPacket.r_stringZ(m_wDoc);
}

void CSE_ALifeItemDocument::STATE_Write(NET_Packet& tNetPacket)
{
    inherited::STATE_Write(tNetPacket);
    tNetPacket.w_stringZ(m_wDoc);
}

void CSE_ALifeItemDocument::UPDATE_Read(NET_Packet& tNetPacket) { inherited::UPDATE_Read(tNetPacket); }
void CSE_ALifeItemDocument::UPDATE_Write(NET_Packet& tNetPacket) { inherited::UPDATE_Write(tNetPacket); }

////////////////////////////////////////////////////////////////////////////
// CSE_ALifeItemGrenade
////////////////////////////////////////////////////////////////////////////
CSE_ALifeItemGrenade::CSE_ALifeItemGrenade(LPCSTR caSection) : CSE_ALifeItem(caSection)
{
    m_ef_weapon_type = READ_IF_EXISTS(pSettings, r_u32, caSection, "ef_weapon_type", u32(-1));
}

CSE_ALifeItemGrenade::~CSE_ALifeItemGrenade() {}
u32 CSE_ALifeItemGrenade::ef_weapon_type() const
{
    VERIFY(m_ef_weapon_type != u32(-1));
    return (m_ef_weapon_type);
}

void CSE_ALifeItemGrenade::STATE_Read(NET_Packet& tNetPacket, u16 size) { inherited::STATE_Read(tNetPacket, size); }
void CSE_ALifeItemGrenade::STATE_Write(NET_Packet& tNetPacket) { inherited::STATE_Write(tNetPacket); }
void CSE_ALifeItemGrenade::UPDATE_Read(NET_Packet& tNetPacket) { inherited::UPDATE_Read(tNetPacket); }
void CSE_ALifeItemGrenade::UPDATE_Write(NET_Packet& tNetPacket) { inherited::UPDATE_Write(tNetPacket); }

////////////////////////////////////////////////////////////////////////////
// CSE_ALifeItemExplosive
////////////////////////////////////////////////////////////////////////////
CSE_ALifeItemExplosive::CSE_ALifeItemExplosive(LPCSTR caSection) : CSE_ALifeItem(caSection) {}
CSE_ALifeItemExplosive::~CSE_ALifeItemExplosive() {}
void CSE_ALifeItemExplosive::STATE_Read(NET_Packet& tNetPacket, u16 size) { inherited::STATE_Read(tNetPacket, size); }
void CSE_ALifeItemExplosive::STATE_Write(NET_Packet& tNetPacket) { inherited::STATE_Write(tNetPacket); }
void CSE_ALifeItemExplosive::UPDATE_Read(NET_Packet& tNetPacket) { inherited::UPDATE_Read(tNetPacket); }
void CSE_ALifeItemExplosive::UPDATE_Write(NET_Packet& tNetPacket) { inherited::UPDATE_Write(tNetPacket); }

////////////////////////////////////////////////////////////////////////////
// CSE_ALifeItemBolt
////////////////////////////////////////////////////////////////////////////
CSE_ALifeItemBolt::CSE_ALifeItemBolt(LPCSTR caSection) : CSE_ALifeItem(caSection)
{
    const bool infinite = READ_IF_EXISTS(pSettings, r_bool, caSection, "infinite", true);
    if (infinite)
    {
        m_flags.set(flUseSwitches, false);
        m_flags.set(flSwitchOffline, false);
        m_flags.set(flCanSave, false);
    }

    m_ef_weapon_type = READ_IF_EXISTS(pSettings, r_u32, caSection, "ef_weapon_type", u32(-1));
}

CSE_ALifeItemBolt::~CSE_ALifeItemBolt() {}
u32 CSE_ALifeItemBolt::ef_weapon_type() const
{
    VERIFY(m_ef_weapon_type != u32(-1));
    return (m_ef_weapon_type);
}

void CSE_ALifeItemBolt::STATE_Write(NET_Packet& tNetPacket) { inherited::STATE_Write(tNetPacket); }
void CSE_ALifeItemBolt::STATE_Read(NET_Packet& tNetPacket, u16 size) { inherited::STATE_Read(tNetPacket, size); }
void CSE_ALifeItemBolt::UPDATE_Write(NET_Packet& tNetPacket) { inherited::UPDATE_Write(tNetPacket); };
void CSE_ALifeItemBolt::UPDATE_Read(NET_Packet& tNetPacket) { inherited::UPDATE_Read(tNetPacket); };
bool CSE_ALifeItemBolt::can_save() const /* noexcept */
{
    return !!m_flags.is(flCanSave);
}
bool CSE_ALifeItemBolt::used_ai_locations() const /* noexcept */ { return false; }

////////////////////////////////////////////////////////////////////////////
// CSE_ALifeItemCustomOutfit
////////////////////////////////////////////////////////////////////////////
CSE_ALifeItemCustomOutfit::CSE_ALifeItemCustomOutfit(LPCSTR caSection) : CSE_ALifeItem(caSection)
{
    m_ef_equipment_type = pSettings->r_u32(caSection, "ef_equipment_type");
}

CSE_ALifeItemCustomOutfit::~CSE_ALifeItemCustomOutfit() {}
u32 CSE_ALifeItemCustomOutfit::ef_equipment_type() const { return (m_ef_equipment_type); }
void CSE_ALifeItemCustomOutfit::STATE_Read(NET_Packet& tNetPacket, u16 size)
{
    inherited::STATE_Read(tNetPacket, size);
}

void CSE_ALifeItemCustomOutfit::STATE_Write(NET_Packet& tNetPacket) { inherited::STATE_Write(tNetPacket); }
void CSE_ALifeItemCustomOutfit::UPDATE_Read(NET_Packet& tNetPacket)
{
    inherited::UPDATE_Read(tNetPacket);
    tNetPacket.r_float_q8(m_fCondition, 0.0f, 1.0f);
}

void CSE_ALifeItemCustomOutfit::UPDATE_Write(NET_Packet& tNetPacket)
{
    inherited::UPDATE_Write(tNetPacket);
    tNetPacket.w_float_q8(m_fCondition, 0.0f, 1.0f);
}

BOOL CSE_ALifeItemCustomOutfit::Net_Relevant() { return (true); }
////////////////////////////////////////////////////////////////////////////
// CSE_ALifeItemHelmet
////////////////////////////////////////////////////////////////////////////
CSE_ALifeItemHelmet::CSE_ALifeItemHelmet(LPCSTR caSection) : CSE_ALifeItem(caSection) {}
CSE_ALifeItemHelmet::~CSE_ALifeItemHelmet() {}
void CSE_ALifeItemHelmet::STATE_Read(NET_Packet& tNetPacket, u16 size) { inherited::STATE_Read(tNetPacket, size); }
void CSE_ALifeItemHelmet::STATE_Write(NET_Packet& tNetPacket) { inherited::STATE_Write(tNetPacket); }
void CSE_ALifeItemHelmet::UPDATE_Read(NET_Packet& tNetPacket)
{
    inherited::UPDATE_Read(tNetPacket);
    tNetPacket.r_float_q8(m_fCondition, 0.0f, 1.0f);
}

void CSE_ALifeItemHelmet::UPDATE_Write(NET_Packet& tNetPacket)
{
    inherited::UPDATE_Write(tNetPacket);
    tNetPacket.w_float_q8(m_fCondition, 0.0f, 1.0f);
}

BOOL CSE_ALifeItemHelmet::Net_Relevant() { return (true); }
