////////////////////////////////////////////////////////////////////////////
//	Module 		: ai_stalker_alife.cpp
//	Created 	: 15.10.2004
//  Modified 	: 15.10.2004
//	Author		: Dmitriy Iassenev
//	Description : Stalker ALife functions
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "base/ai_space.h"
#include "base/alife_space.h"
#include "item/Inventory.h"
#include "item/PDA.h"
#include "item/Weapon.h"
#include "item/CustomDetector.h"
#include "alife/ef_storage.h"
#include "alife/ef_primary.h"
#include "alife/ef_pattern.h"
#include "base/trade_terms.h"
#include "base/clsid_game.h"
#include "xrCommon/xr_hash_map.h"
#include "object/Entity.h"
#include "base/game_event.h"
#include "object/GameObject.h"
#include "item/inventory_item.h"
#include "item/InventoryOwner.h"
#include "item/item_list.h"
#include "object/Level.h"
#include "base/inventory_space.h"
#include "base/xrMessages.h"
#include "xrCore/Tuning.h"

namespace
{
// How he chooses a weapon for each of his slots. A kind is the ef_weapon_type of a weapon.
struct WeaponChoice
{
    xr_vector<int> knife_kinds, secondary_kinds, primary_kinds, grenade_kinds;
    float in_slot_bonus, same_condition;
    u32 boxes_taken, boxes_enough;

    void Read(const Tuning::Section& in)
    {
        in(knife_kinds, "knife_kinds");
        in(secondary_kinds, "secondary_kinds");
        in(primary_kinds, "primary_kinds");
        in(grenade_kinds, "grenade_kinds");
        in(in_slot_bonus, "in_slot_bonus");
        in(same_condition, "same_condition");
        in(boxes_taken, "boxes_taken");
        in(boxes_enough, "boxes_enough");
    }
};
const Tuning::Table<WeaponChoice> g_weapon_choice{"engine_weapon_choice"};

// A weapon's tier: the first of the rank_N lists of mp_ranks.ltx that names it. The lists are the multiplayer tables;
// here they only order weapons for an NPC that picks one up. Asked from several threads.
u32 weapon_rank(const shared_str& section)
{
    static const auto lists = []
    {
        std::array<pcstr, 5> items;
        string32 rank;
        for (u32 i = 0; i < items.size(); ++i)
        {
            xr_sprintf(rank, "rank_%u", i);
            items[i] = pSettings->r_string(rank, "available_items");
        }
        return items;
    }();
    thread_local xr_flat_hash_map<shared_str, u32> known;
    const auto [it, fresh] = known.try_emplace(section, 0);
    if (!fresh)
        return it->second;

    if (const auto list = std::ranges::find_if(lists, [&](pcstr items) { return strstr(items, section.c_str()); });
        list != lists.end())
        return it->second = u32(list - lists.begin());

    // A weapon no list mentions is of the lowest tier: a note about the data, once.
    static std::mutex lock;
    static xr_flat_hash_set<shared_str> missing;
    std::lock_guard guard(lock);
    if (missing.insert(section).second)
        Msg("* Weapon [%s] is in no rank_N list of mp_ranks.ltx: NPCs count it among the lowest", section.c_str());
    return 0;
}
} // namespace

IC bool CAI_Stalker::CTradeItem::operator<(const CTradeItem& trade_item) const
{
    return (m_item->object().ID() < trade_item.m_item->object().ID());
}

IC bool CAI_Stalker::CTradeItem::operator==(u16 id) const { return (m_item->object().ID() == id); }
bool CAI_Stalker::tradable_item(CInventoryItem* inventory_item, const u16& current_owner_id)
{
    if (!inventory_item->useful_for_NPC())
        return (false);

    if (CLSID_DEVICE_PDA == inventory_item->object().CLS_ID)
    {
        CPda* pda = smart_cast<CPda*>(inventory_item);
        VERIFY(pda);
        if (pda->GetOriginalOwnerID() == current_owner_id)
            return (false);
    }

    return trade_terms().find(false, inventory_item->object().cNameSect());
}

u32 CAI_Stalker::fill_items(CInventory& inventory, CGameObject* old_owner, ALife::_OBJECT_ID new_owner_id)
{
    u32 result = 0;
    for (const auto& item : inventory.m_all)
    {
        if (!tradable_item(item, old_owner->ID()))
            continue;

        m_temp_items.emplace_back(item, old_owner->ID(), new_owner_id);
        result += item->Cost();
    }

    return result;
}

IC void CAI_Stalker::buy_item_virtual(CTradeItem& item)
{
    item.m_new_owner_id = ID();
    m_total_money -= item.m_item->Cost();
}

void CAI_Stalker::choose_food()
{
    // stalker cannot change food due to the game design :-(((
    return;
}

void CAI_Stalker::attach_available_ammo(CWeapon* weapon)
{
    if (!weapon || weapon->m_ammoTypes.empty())
        return;

    u32 count = 0;
    for (auto& tradeItem : m_temp_items)
    {
        if (m_total_money < tradeItem.m_item->Cost())
            continue;

        if (std::find(weapon->m_ammoTypes.begin(), weapon->m_ammoTypes.end(), tradeItem.m_item->object().cNameSect()) ==
            weapon->m_ammoTypes.end())
            continue;

        buy_item_virtual(tradeItem);

        ++count;
        if (count >= g_weapon_choice->boxes_taken)
            break;
    }
}

void CAI_Stalker::choose_weapon(ALife::EWeaponPriorityType weapon_priority_type)
{
    CTradeItem* best_weapon = nullptr;
    float best_value = -1.f;
    ai().ef_storage().non_alife().member() = this;

    for (auto& tradeItem : m_temp_items)
    {
        if (m_total_money < tradeItem.m_item->Cost())
            continue;

        ai().ef_storage().non_alife().member_item() = &tradeItem.m_item->object();

        int j = ai().ef_storage().m_pfPersonalWeaponType->dwfGetWeaponType();
        float current_value = -1.f;
        switch (weapon_priority_type)
        {
        case ALife::eWeaponPriorityTypeKnife:
        {
            if (!std::ranges::contains(g_weapon_choice->knife_kinds, j))
                continue;
            current_value = ai().ef_storage().m_pfItemValue->ffGetValue();
            if (tradeItem.m_item->m_ItemCurrPlace.type == eItemPlaceSlot)
                current_value += g_weapon_choice->in_slot_bonus;

            break;
        }
        case ALife::eWeaponPriorityTypeSecondary:
        {
            if (!std::ranges::contains(g_weapon_choice->secondary_kinds, j))
                continue;
            current_value = ai().ef_storage().m_pfSmallWeaponValue->ffGetValue();
            if (tradeItem.m_item->m_ItemCurrPlace.type == eItemPlaceSlot)
                current_value += g_weapon_choice->in_slot_bonus;
            break;
        }
        case ALife::eWeaponPriorityTypePrimary:
        {
            if (!std::ranges::contains(g_weapon_choice->primary_kinds, j))
                continue;
            current_value = ai().ef_storage().m_pfMainWeaponValue->ffGetValue();
            if (tradeItem.m_item->m_ItemCurrPlace.type == eItemPlaceSlot)
                current_value += g_weapon_choice->in_slot_bonus;
            break;
        }
        case ALife::eWeaponPriorityTypeGrenade:
        {
            if (!std::ranges::contains(g_weapon_choice->grenade_kinds, j))
                continue;
            current_value = ai().ef_storage().m_pfItemValue->ffGetValue();
            if (tradeItem.m_item->m_ItemCurrPlace.type == eItemPlaceSlot)
                current_value += g_weapon_choice->in_slot_bonus;
            break;
        }
        default: NODEFAULT;
        }

        if ((current_value > best_value))
        {
            best_value = current_value;
            best_weapon = &tradeItem;
        }
    }
    if (best_weapon)
    {
        buy_item_virtual(*best_weapon);
        attach_available_ammo(smart_cast<CWeapon*>(best_weapon->m_item));
    }
}

void CAI_Stalker::choose_medikit()
{
    // stalker cannot change medikit due to the game design :-(((
    return;
}

void CAI_Stalker::choose_detector()
{
    CTradeItem* best_detector = nullptr;
    float best_value = -1.f;
    ai().ef_storage().non_alife().member() = this;

    for (auto& tradeItem : m_temp_items)
    {
        if (m_total_money < tradeItem.m_item->Cost())
            continue;

        CCustomDetector* detector = smart_cast<CCustomDetector*>(tradeItem.m_item);
        if (!detector)
            continue;

        // evaluating item
        ai().ef_storage().non_alife().member_item() = detector;
        float current_value = ai().ef_storage().m_pfDetectorType->ffGetValue();
        // choosing the best item
        if ((current_value > best_value))
        {
            best_detector = &tradeItem;
            best_value = current_value;
        }
    }
    if (best_detector)
        buy_item_virtual(*best_detector);
}

void CAI_Stalker::choose_equipment()
{
    // stalker cannot change their equipment due to the game design :-(((
    return;
}

void CAI_Stalker::select_items()
{
    if (!m_can_select_items)
        return;

    if (m_can_select_weapon)
    {
        choose_weapon(ALife::eWeaponPriorityTypeKnife);
        choose_weapon(ALife::eWeaponPriorityTypeSecondary);
        choose_weapon(ALife::eWeaponPriorityTypePrimary);
        choose_weapon(ALife::eWeaponPriorityTypeGrenade);
    }

    choose_food();
    choose_medikit();
    choose_detector();
    choose_equipment();
}

void CAI_Stalker::update_sell_info()
{
    m_total_money = get_money();
    u32 money_delta = fill_items(inventory(), this, ALife::_OBJECT_ID(-1));
    m_total_money += money_delta;
    std::sort(m_temp_items.begin(), m_temp_items.end());
    select_items();

    for (const auto& item : inventory().m_all)
    {
        if (!tradable_item(item, ID()))
            m_temp_items.emplace_back(item, ID(), ID());
    }
}

bool CAI_Stalker::can_sell(CInventoryItem* item)
{
    if (READ_IF_EXISTS(pSettings, r_bool, cNameSect(), "is_trader", false))
        return (tradable_item(item, ID()));

    update_sell_info();
    xr_vector<CTradeItem>::const_iterator I = std::find(m_temp_items.begin(), m_temp_items.end(), item->object().ID());
    VERIFY(I != m_temp_items.end());
    const bool sells = (*I).m_new_owner_id != ID();
    m_temp_items.clear();
    return (sells);
}

bool CAI_Stalker::AllowItemToTrade(CInventoryItem const* item, const SInvItemPlace& place) const
{
    if (!g_Alive())
        return trade_terms().shows_item(item->object().cNameSect());

    return (const_cast<CAI_Stalker*>(this)->can_sell(const_cast<CInventoryItem*>(item)));
}

bool CAI_Stalker::non_conflicted(const CInventoryItem* item, const CWeapon* new_weapon) const
{
    if (item == new_weapon)
        return (true);

    const CWeapon* weapon = smart_cast<const CWeapon*>(item);
    if (!weapon)
        return (true);

    return (weapon->ef_weapon_type() != new_weapon->ef_weapon_type());
}

bool CAI_Stalker::enough_ammo(const CWeapon* new_weapon) const
{
    u32 ammo_box_count = 0;

    for (const auto& item : inventory().m_all)
    {
        if (std::find(new_weapon->m_ammoTypes.begin(), new_weapon->m_ammoTypes.end(), item->object().cNameSect()) ==
            new_weapon->m_ammoTypes.end())
            continue;

        ++ammo_box_count;
        if (ammo_box_count >= g_weapon_choice->boxes_enough)
            return (true);
    }

    return (false);
}

bool CAI_Stalker::conflicted(
    const CInventoryItem* item, const CWeapon* new_weapon, bool new_wepon_enough_ammo, int new_weapon_rank) const
{
    if (non_conflicted(item, new_weapon))
        return (false);

    const CWeapon* weapon = smart_cast<const CWeapon*>(item);
    VERIFY(weapon);

    bool current_weapon_enough_ammo = enough_ammo(weapon);
    if (current_weapon_enough_ammo && !new_wepon_enough_ammo)
        return (true);

    if (!current_weapon_enough_ammo && new_wepon_enough_ammo)
        return (false);

    if (!fsimilar(weapon->GetCondition(), new_weapon->GetCondition(), g_weapon_choice->same_condition))
        return (weapon->GetCondition() >= new_weapon->GetCondition());

    if (weapon->ef_weapon_type() != new_weapon->ef_weapon_type())
        return (weapon->Cost() >= new_weapon->Cost());

    if (const u32 rank = weapon_rank(weapon->cNameSect()); rank != u32(new_weapon_rank))
        return rank >= u32(new_weapon_rank);

    return (true);
}

bool CAI_Stalker::can_take(CInventoryItem const* item)
{
    const CWeapon* new_weapon = smart_cast<const CWeapon*>(item);
    if (!new_weapon)
        return (false);

    bool new_weapon_enough_ammo = enough_ammo(new_weapon);
    u32 new_weapon_rank = weapon_rank(new_weapon->cNameSect());

    for (const auto& existing_item : inventory().m_all)
        if (conflicted(existing_item, new_weapon, new_weapon_enough_ammo, new_weapon_rank))
            return (false);

    return (true);
}

void CAI_Stalker::remove_personal_only_ammo(const CInventoryItem* item)
{
    const CWeapon* weapon = smart_cast<const CWeapon*>(item);
    VERIFY(weapon);

    xr_vector<shared_str>::const_iterator I = weapon->m_ammoTypes.begin();
    xr_vector<shared_str>::const_iterator E = weapon->m_ammoTypes.end();
    for (; I != E; ++I)
    {
        bool found = false;

        auto i = inventory().m_all.begin();
        auto e = inventory().m_all.end();
        for (; i != e; ++i)
        {
            if ((*i)->object().ID() == weapon->ID())
                continue;

            const CWeapon* temp = smart_cast<const CWeapon*>(*i);
            if (!temp)
                continue;

            if (std::find(temp->m_ammoTypes.begin(), temp->m_ammoTypes.end(), *I) == temp->m_ammoTypes.end())
                continue;

            found = true;
            break;
        }

        if (found)
            continue;

        for (i = inventory().m_all.begin(); i != e; ++i)
        {
            if (xr_strcmp(*I, (*i)->object().cNameSect()))
                continue;

            (*i)->object().DestroyObject();
        }
    }
}

void CAI_Stalker::update_conflicted(CInventoryItem* item, const CWeapon* new_weapon)
{
    if (non_conflicted(item, new_weapon))
        return;

    remove_personal_only_ammo(item);
    item->SetDropManual(TRUE);
}

void CAI_Stalker::on_after_take(const CGameObject* object)
{
    if (!g_Alive())
        return;

    if (!READ_IF_EXISTS(pSettings, r_bool, cNameSect(), "use_single_item_rule", true))
        return;

    const CWeapon* new_weapon = smart_cast<const CWeapon*>(object);
    if (!new_weapon)
        return;

    for (const auto& item : inventory().m_all)
        update_conflicted(item, new_weapon);
}
