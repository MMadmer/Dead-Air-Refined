#include "StdAfx.h"
#include "item/Inventory.h"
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
#include "base/xrMessages.h"

static u32 const ammo_to_cost_map_koef = 3;
class next_weapon_searcher
{
public:
    using exception_items_t = xr_set<PIItem>;
    next_weapon_searcher(const priority_group& pg, PIItem& best_fit, exception_items_t& except_set, bool ignore_ammo)
        : m_prior_group(pg),  m_except_set(except_set), m_best_fit(best_fit), m_ignore_ammo(ignore_ammo)
    {
        // XXX: Why??
        m_best_fit = nullptr;
    };

    next_weapon_searcher(next_weapon_searcher const& copy)
        : m_prior_group(copy.m_prior_group), m_except_set(copy.m_except_set), m_best_fit(copy.m_best_fit),
          m_best_fit_cost(copy.m_best_fit_cost), m_best_fit_ammo_elapsed(copy.m_best_fit_ammo_elapsed),
          m_ignore_ammo(copy.m_ignore_ammo){};

    void operator()(PIItem const& item)
    {
        if (!item)
            return;

        CGameObject* tmp_obj = item->cast_game_object();
        if (!tmp_obj)
            return;

        if (m_except_set.find(item) != m_except_set.end())
            return;

        if (!m_prior_group.is_item_in_group(tmp_obj->cNameSect()))
            return;

        CWeapon* tmp_weapon = smart_cast<CWeapon*>(tmp_obj);
        if (!tmp_weapon)
            return;

        u32 tmp_ammo_count = tmp_weapon->GetAmmoElapsed();
        u32 tmp_cost = tmp_weapon->Cost();

        if (!tmp_ammo_count && !m_ignore_ammo)
            return;

        if (!m_best_fit)
        {
            m_best_fit = item;
            m_best_fit_cost = tmp_weapon->Cost();
            m_best_fit_ammo_elapsed = tmp_weapon->GetAmmoElapsed();
            return;
        }

        if ((tmp_cost + (tmp_ammo_count * ammo_to_cost_map_koef)) >
            (m_best_fit_cost + (m_best_fit_ammo_elapsed * ammo_to_cost_map_koef)))
        {
            m_best_fit = item;
            m_best_fit_cost = tmp_weapon->Cost();
            m_best_fit_ammo_elapsed = tmp_weapon->GetAmmoElapsed();
            return;
        }
    };

private:
    next_weapon_searcher& operator=(next_weapon_searcher const& copy) = delete;
    const priority_group& m_prior_group;
    exception_items_t& m_except_set;
    PIItem& m_best_fit;
    u32 m_best_fit_cost{};
    u32 m_best_fit_ammo_elapsed{};
    bool m_ignore_ammo;
}; // class next_weapon_searcher

static u32 const exception_items_clear_time = 2000; // 2 seconds
PIItem CInventory::GetNextItemInActiveSlot(u8 const priority_value, bool ignore_ammo)
{
    if (m_next_item_iteration_time + exception_items_clear_time <= Device.dwTimeGlobal)
    {
        m_next_items_exceptions.clear();
        m_next_items_exceptions.insert(ActiveItem());
    }
    PIItem best_fit = nullptr;
    const priority_group& tmp_prior_group = GetPriorityGroup(priority_value, m_iActiveSlot);
    next_weapon_searcher tmp_predicate(tmp_prior_group, best_fit, m_next_items_exceptions, ignore_ammo);

    std::for_each(m_ruck.begin(), m_ruck.end(), tmp_predicate);
    if (best_fit)
    {
        m_next_items_exceptions.insert(best_fit);
        m_next_item_iteration_time = Device.dwTimeGlobal;
        return best_fit;
    }

    u8 next_priority_group = priority_value + 1;
    if (next_priority_group == qs_priorities_count)
    {
        if (ignore_ammo)
        {
            m_next_items_exceptions.clear();
            m_next_items_exceptions.insert(ActiveItem());
            return nullptr;
        }
        return GetNextItemInActiveSlot(0, true);
    }
    return GetNextItemInActiveSlot(next_priority_group, ignore_ammo);
};

bool CInventory::ActivateNextItemInActiveSlot()
{
    if (m_iActiveSlot == NO_ACTIVE_SLOT)
    {
        return false;
    }

    if (!IsOfViewEntity())
        return false;

    PIItem new_item = GetNextItemInActiveSlot(0, false);

    if (!new_item)
    {
        return false; // only 1 item for this slot
    }

    PIItem current_item = ActiveItem();

    bool res;
    if (current_item)
    {
        res = Ruck(current_item);
        R_ASSERT(res);
        Level().Post({ GEG_PLAYER_ITEM2RUCK, current_item->object().H_Parent()->ID(),
            GameEvent::Object{ current_item->object().ID() } });
    }

    res = Slot(m_iActiveSlot, new_item);
    R_ASSERT(res);
    Level().Post({ GEG_PLAYER_ITEM2SLOT, new_item->object().H_Parent()->ID(),
        GameEvent::ItemToSlot{ new_item->object().ID(), m_iActiveSlot } });

    // activate
    Level().Post({ GEG_PLAYER_ACTIVATE_SLOT, new_item->object().H_Parent()->ID(), GameEvent::Slot{ m_iActiveSlot } });

    return true;
}

namespace
{
enum enum_priorities_groups
{
    epg_pistols = 0x00,
    epg_shotgun,
    epg_assault,
    epg_sniper_rifels,
    epg_heavy_weapons,
    epg_groups_count
};

constexpr pcstr groups_names[] = {"pistols", "shotgun", "assault", "sniper_rifles", "heavy_weapons"};

// What the next weapon of a slot is looked for among, the first group first.
constexpr u8 slot2_priorities[] = {epg_pistols, epg_shotgun, epg_assault, epg_heavy_weapons, epg_sniper_rifels};
constexpr u8 slot3_priorities[] = {epg_assault, epg_sniper_rifels, epg_shotgun, epg_heavy_weapons, epg_assault};
} // namespace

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
    max_belt = pSettings->read_if_exists<s32>("inventory", "max_belt", 5);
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

    static_assert(epg_groups_count == qs_priorities_count && std::size(groups_names) == qs_priorities_count);
    for (u32 i = 0; i < qs_priorities_count; ++i)
        groups[i].init_group("deathmatch_team0", groups_names[i]);
}

const priority_group& CInventory::GetPriorityGroup(u8 const priority_value, u16 slot)
{
    R_ASSERT(priority_value < qs_priorities_count);
    if (slot == INV_SLOT_2)
        return rules().groups[slot2_priorities[priority_value]];
    if (slot == INV_SLOT_3)
        return rules().groups[slot3_priorities[priority_value]];

    static const priority_group none;
    return none;
}

priority_group::priority_group() {}
void priority_group::init_group(shared_str const& game_section, shared_str const& line)
{
    shared_str tmp_string = pSettings->r_string(game_section, line.c_str());
    string256 dststr;
    u32 count = _GetItemCount(tmp_string.c_str());
    for (u32 i = 0; i < count; ++i)
    {
        _GetItem(tmp_string.c_str(), i, dststr);
        m_sections.insert(shared_str(dststr));
    }
}

bool priority_group::is_item_in_group(shared_str const& section_name) const
{
    return m_sections.find(section_name) != m_sections.end();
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
