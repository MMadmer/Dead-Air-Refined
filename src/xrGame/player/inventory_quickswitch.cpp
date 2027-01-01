#include "StdAfx.h"
#include "item/Inventory.h"
#include "item/carried_data.h"
#include "item/Weapon.h"
#include "item/Grenade.h"
#include "player/Actor.h"
#include "xrCore/xr_ini.h"
#include "base/game_event.h"
#include "object/GameObject.h"
#include "item/inventory_item.h"
#include "item/InventoryOwner.h"
#include "item/item_list.h"
#include "object/Level.h"
#include "base/inventory_space.h"
#include "base/tuned_number.h"
#include "base/xrMessages.h"
#include "xrXms/xms_interface.h"

CInventory::Rules& CInventory::rules()
{
    static Rules read;
    return read;
}

void CInventory::RereadRules()
{
    rules() = Rules();
    // The player's quick slots show pictures the settings name.
    if (g_actor)
        g_actor->inventory().InvalidateState();
}

CInventory::Rules::Rules()
{
    max_weight = pSettings->r_float("inventory", "max_weight");
    worn_weight = tuned_number(*pSettings, "inventory", "worn_weight", g_inventory_usual->worn_weight, 0.f, 1.f);
    max_belt = pSettings->read_if_exists<s32>("inventory", "max_belt", s32(g_inventory_usual->max_belt));
    ammo_belt = pSettings->read_if_exists<bool>("inventory", "use_ammo_belt", false);

    // The slot that is no slot.
    slots.emplace_back(CInventorySlot{});
    for (u32 i = 1;; ++i)
    {
        string256 persistent, active;
        xr_sprintf(persistent, "slot_persistent_%u", i);
        xr_sprintf(active, "slot_active_%u", i);
        if (!pSettings->line_exist("inventory", persistent) || !pSettings->line_exist("inventory", active))
            break;
        slots.emplace_back(CInventorySlot{
            nullptr, !!pSettings->r_bool("inventory", persistent), !!pSettings->r_bool("inventory", active)});
    }

    // The slots a module has a place for: they are worn, and never come into the hands.
    static_assert(XMS::PlaceRow::FirstFree == SLOTS_COUNT && XMS::PlaceRow::LastFree == LAST_SLOT &&
        XMS::PlaceRow::Hidden == std::array<u16, 3>{PDA_SLOT, TORCH_SLOT, ARTEFACT_SLOT});
    for (const XMS::PlaceRow& place : XMS::Interface().places)
    {
        if (slots.size() <= place.slot)
            slots.resize(place.slot + 1, CInventorySlot{nullptr, true, false, true});
        if (CInventorySlot& slot = slots[place.slot]; slot.m_bShut)
            slot = CInventorySlot{nullptr, false, false};
    }
}

void CInventory::ActivateNextGrenadeDeffered()
{
    m_isActivatingNextGrenade = HasNextGrenade();
    if (m_isActivatingNextGrenade)
        Activate(NO_ACTIVE_SLOT);
}

PIItem CInventory::GetNextGrenade()
{
    const int count_types = int(m_available_grenade_types.size());

    if (count_types > 1)
    {
        int curr_num = 0;
        for (auto grenade_type : m_available_grenade_types)
        {
            if (!xr_strcmp(ActiveItem()->cast_game_object()->cNameSect(), grenade_type))
                break;
            curr_num++;
        }
        int next_num = curr_num + 1;
        if (next_num >= count_types)
            next_num = 0;

        shared_str sect_next_grn = m_available_grenade_types[next_num];

        return m_ruck.find(sect_next_grn, [](PIItem item) { return smart_cast<CGrenade*>(item) != nullptr; });
    }

    return nullptr;
}

bool CInventory::ActivateNextGrenade()
{
    if (m_iActiveSlot == NO_ACTIVE_SLOT)
        return false;

    if (!IsOfViewEntity())
        return false;

    PIItem new_item = GetNextGrenade();
    if (!new_item)
        return false;

    PIItem current_item = ActiveItem();
    if (current_item)
    {
        m_isActivatingNextGrenade = false;
        Ruck(current_item);
        Slot(new_item->BaseSlot(), new_item);
    }
    return true;
}
