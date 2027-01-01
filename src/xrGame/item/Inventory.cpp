#include "pch_script.h"
#include "item/Inventory.h"
#include "item/inventory_holder.h"
#include "item/CustomOutfit.h"
#include "item/Weapon.h"
#include "item/WeaponAmmo.h"
#include "item/Grenade.h"

#include "item/item_container.h"
#include "item/item_events.h"
#include "item/item_room.h"

#include "item/eatable_item.h"
#include "xrScriptEngine/script_engine.hpp"
#include "base/xrMessages.h"
#include "xrEngine/xr_level_controller.h"
#include "object/Level.h"
#include "item/player_hud.h"
#include "item/HandsHold.h"

#include <atomic>
#include <iterator>
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "base/game_event.h"
#include "object/GameObject.h"
#include "item/HudItem.h"
#include "item/InventoryOwner.h"
#include "base/item_def.h"
#include "item/HandsDirector.h"
#include "object/Screen.h"
#include "base/section_defs.h"
#include "item/WeaponMagazined.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"

int g_auto_ammo_unload = 0;

CInventory::CInventory(IInventoryHolder& holder)
    : m_isActivatingNextGrenade(false), m_slots(rules().slots), m_iLastSlot(u16(m_slots.size() - 1)), m_holder(holder),
      m_fMaxWeight(rules().max_weight), m_iMaxBelt(rules().max_belt)
{
    InvalidateState();
}

CInventory::~CInventory() {}

CInventoryOwner* CInventory::GetOwner() const { return m_holder.holder_character(); }
IPlayer* CInventory::OwnerActor() const { return player_of(GetOwner()); }
bool CInventory::IsOfViewEntity() const { return Level().CurrentViewEntity() == &m_holder.holder_object(); }

void CInventory::Clear()
{
    for (const PIItem item : m_all)
        item->m_pInventory = nullptr;
    m_all.clear();
    m_ruck.clear();
    m_belt.clear();
    m_drop_queue.clear();

    for (u16 i = FirstSlot(); i <= LastSlot(); i++)
        m_slots[i].m_pIItem = nullptr;

    InvalidateState();
}

void CInventory::Take(CGameObject* pObj, bool bNotActivate, bool strict_placement)
{
    CInventoryItem* pIItem = smart_cast<CInventoryItem*>(pObj);
    VERIFY(pIItem);
    VERIFY(!pIItem->m_pInventory);

    pIItem->m_pInventory = this;
    pIItem->SetDropManual(FALSE);
    pIItem->AllowTrade();

    m_all.push_back(pIItem);

    if (!strict_placement)
        pIItem->m_ItemCurrPlace.type = eItemPlaceUndefined;

    bool result = false;
    switch (pIItem->m_ItemCurrPlace.type)
    {
    case eItemPlaceBelt:
        result = Belt(pIItem, strict_placement);
        if (!result)
            pIItem->m_ItemCurrPlace.type = eItemPlaceUndefined;

        break;
    case eItemPlaceRuck:
        result = Ruck(pIItem, strict_placement);
        if (!result)
            pIItem->m_ItemCurrPlace.type = eItemPlaceUndefined;

        break;
    case eItemPlaceSlot:
        result = Slot(pIItem->m_ItemCurrPlace.slot_id, pIItem, bNotActivate, strict_placement);
        if (!result)
            pIItem->m_ItemCurrPlace.type = eItemPlaceUndefined;
        break;
    }

    if (pIItem->CurrPlace() == eItemPlaceUndefined)
    {
        const bool defaultToRuck = pIItem->RuckDefault();

        if (!defaultToRuck)
        {
            if (CanPutInSlot(pIItem, pIItem->BaseSlot()))
            {
                result = Slot(pIItem->BaseSlot(), pIItem, bNotActivate, strict_placement);
            }
            else if (CanPutInBelt(pIItem))
            {
                result = Belt(pIItem, strict_placement);
            }
        }

        if (!result)
        {
            result = Ruck(pIItem, strict_placement);
            VERIFY(result);
            CWeaponMagazined* pWeapon = smart_cast<CWeaponMagazined*>(pIItem);
            if (pWeapon && result && !defaultToRuck && g_auto_ammo_unload && GetOwner())
            {
                pWeapon->UnloadMagazine();
            }
        }
    }

    m_holder.OnItemTake(pIItem);

    InvalidateState();

    pIItem->object().processing_deactivate();
    VERIFY(pIItem->CurrPlace() != eItemPlaceUndefined);

    screen::item_taken(pIItem, m_holder, IsOfViewEntity());
}

bool CInventory::DropItem(CGameObject* pObj, bool just_before_destroy, bool dont_create_shell)
{
    CInventoryItem* pIItem = smart_cast<CInventoryItem*>(pObj);
    // An item that was refused is given back too.
    if (!pIItem || pIItem->m_pInventory != this)
        return false;
    VERIFY(pIItem->m_ItemCurrPlace.type != eItemPlaceUndefined);

    pIItem->object().processing_activate();

    switch (pIItem->CurrPlace())
    {
    case eItemPlaceBelt:
    {
        VERIFY(InBelt(pIItem));
        if (!m_belt.erase(pIItem))
            Msg("! ERROR: CInventory::Drop item not found in belt...");
        pIItem->object().processing_deactivate();
    }
    break;
    case eItemPlaceRuck:
    {
        VERIFY(InRuck(pIItem));
        if (!m_ruck.erase(pIItem))
            Msg("! ERROR: CInventory::Drop item not found in ruck...");
    }
    break;
    case eItemPlaceSlot:
    {
        VERIFY(InSlot(pIItem));
        if (m_iActiveSlot == pIItem->CurrSlot())
        {
            IPlayer* const player = OwnerActor();
            if (!player || player->body().g_Alive())
            {
                if (just_before_destroy)
                {
                    Activate(NO_ACTIVE_SLOT, true);
                }
                else
                {
                    Activate(NO_ACTIVE_SLOT);
                }
            }
        }
        m_slots[pIItem->CurrSlot()].m_pIItem = nullptr;
        pIItem->object().processing_deactivate();
    }
    break;
    default: Msg("! CInventory::Drop item [%s] has no place", pIItem->object().cName().c_str());
    }
    if (!m_all.erase(pIItem))
        Msg("! CInventory::Drop item not found in inventory!!!");

    pIItem->m_pInventory = nullptr;
    InvalidateState();

    m_holder.OnItemDrop(pIItem, just_before_destroy);
    m_drop_last_frame = true;

    if (IsOfViewEntity())
        screen::item_lost(pIItem);

    pObj->H_SetParent(nullptr, dont_create_shell);
    return true;
}

void CInventory::Forget(PIItem pIItem)
{
    m_all.erase(pIItem);
    m_ruck.erase(pIItem);
    m_belt.erase(pIItem);
    for (CInventorySlot& slot : m_slots)
    {
        if (slot.m_pIItem == pIItem)
            slot.m_pIItem = nullptr;
    }
    pIItem->m_pInventory = nullptr;

    InvalidateState();
}

//положить вещь в слот
bool CInventory::Slot(u16 slot_id, PIItem pIItem, bool bNotActivate, bool strict_placement)
{
    VERIFY(pIItem);

    if (slot_id == NO_ACTIVE_SLOT || slot_id >= m_slots.size() || m_slots[slot_id].m_bShut)
        return false;

    if (ItemFromSlot(slot_id) == pIItem)
        return false;

    if (!strict_placement && !CanPutInSlot(pIItem, slot_id))
    {

        return false;
    }

    // A place kept in the save stands, even when the slot is taken already: by an item that had no place yet, or by one
    // that claims the same slot in the save.
    if (PIItem const other = ItemFromSlot(slot_id))
        Ruck(other, true);

    m_slots[slot_id].m_pIItem = pIItem;

    //удалить из рюкзака или пояса
    m_ruck.erase(pIItem);
    m_belt.erase(pIItem);

    bool in_slot = InSlot(pIItem);
    if (in_slot && (pIItem->CurrSlot() != slot_id))
    {
        if (GetActiveSlot() == pIItem->CurrSlot())
            Activate(NO_ACTIVE_SLOT);

        m_slots[pIItem->CurrSlot()].m_pIItem = nullptr;
    }

    if ((m_iActiveSlot == slot_id) || ((m_iActiveSlot == NO_ACTIVE_SLOT) && (m_iNextActiveSlot == NO_ACTIVE_SLOT) && (!bNotActivate)))
    {
        Activate(slot_id);
    }
    SInvItemPlace p = pIItem->m_ItemCurrPlace;
    m_holder.OnItemSlot(pIItem, pIItem->m_ItemCurrPlace);
    pIItem->m_ItemCurrPlace.type = eItemPlaceSlot;
    pIItem->m_ItemCurrPlace.slot_id = slot_id;
    InvalidateState();
    pIItem->OnMoveToSlot(p);

    pIItem->object().processing_activate();

    return true;
}

bool CInventory::Belt(PIItem pIItem, bool strict_placement)
{
    if (!strict_placement && !CanPutInBelt(pIItem))
        return false;

    //вещь была в слоте
    bool in_slot = InSlot(pIItem);
    if (in_slot)
    {
        if (GetActiveSlot() == pIItem->CurrSlot())
            Activate(NO_ACTIVE_SLOT);

        m_slots[pIItem->CurrSlot()].m_pIItem = nullptr;
    }

    m_ruck.erase(pIItem);
    m_belt.push_back(pIItem);

    InvalidateState();

    SInvItemPlace p = pIItem->m_ItemCurrPlace;
    pIItem->m_ItemCurrPlace.type = eItemPlaceBelt;
    m_holder.OnItemBelt(pIItem, p);
    pIItem->OnMoveToBelt(p);

    if (in_slot)
        pIItem->object().processing_deactivate();

    pIItem->object().processing_activate();

    return true;
}

bool CInventory::Ruck(PIItem pIItem, bool strict_placement)
{
    if (!strict_placement && !CanPutInRuck(pIItem))
        return false;

    bool in_slot = InSlot(pIItem);
    //вещь была в слоте
    if (in_slot)
    {
        if (GetActiveSlot() == pIItem->CurrSlot())
            Activate(NO_ACTIVE_SLOT);

        m_slots[pIItem->CurrSlot()].m_pIItem = nullptr;
    }

    m_belt.erase(pIItem);
    m_ruck.push_back(pIItem);

    InvalidateState();

    m_holder.OnItemRuck(pIItem, pIItem->m_ItemCurrPlace);
    SInvItemPlace prev_place = pIItem->m_ItemCurrPlace;
    pIItem->m_ItemCurrPlace.type = eItemPlaceRuck;
    pIItem->OnMoveToRuck(prev_place);

    if (in_slot)
        pIItem->object().processing_deactivate();

    CGrenade* pGrenade = smart_cast<CGrenade*>(pIItem);
    if (pGrenade)
    {
        bool new_type = true;
        for (auto grenade_type : m_available_grenade_types)
        {
            if (!xr_strcmp(pGrenade->cNameSect(), grenade_type))
                new_type = false;
        }
        if (new_type)
        {
            m_available_grenade_types.push_back(pGrenade->cNameSect());
            std::sort(m_available_grenade_types.begin(), m_available_grenade_types.end());
        }
    }

    return true;
}

bool CInventory::RepackBelt()
{
    TIItemContainer candidates = m_belt.items();
    std::sort(candidates.begin(), candidates.end(), item_room::greater);

    TIItemContainer packed;
    TIItemContainer overflow;
    const u32 width = BeltWidth();

    for (PIItem item : candidates)
    {
        if (width && packed.size() < width && item_room::fits(packed, item, width, 1))
            packed.push_back(item);
        else
            overflow.push_back(item);
    }

    if (overflow.empty())
        return false;

    // Commit the valid subset first so Ruck can move overflow without reprocessing it as belt content.
    m_belt.clear();
    for (PIItem item : packed)
        m_belt.push_back(item);
    for (PIItem item : overflow)
        Ruck(item, true);

    return true;
}

void CInventory::Activate(u16 slot, bool bForce)
{
    PIItem tmp_item = nullptr;
    if (slot != NO_ACTIVE_SLOT)
        tmp_item = ItemFromSlot(slot);

    if (tmp_item && IsSlotBlocked(tmp_item) && (!bForce))
    {
        // to restore after unblocking ...
        SetPrevActiveSlot(slot);
        return;
    }

    if (GetActiveSlot() == slot || (GetNextActiveSlot() == slot && !bForce))
    {
        m_iNextActiveSlot = slot;
        return;
    }

    R_ASSERT2(slot <= LastSlot(), make_string("wrong slot number. Slot = %d, LastSlot() = %d", slot, LastSlot()).c_str());

    if (slot != NO_ACTIVE_SLOT && !m_slots[slot].CanBeActivated())
        return;

    //активный слот не выбран
    if (GetActiveSlot() == NO_ACTIVE_SLOT)
    {
        if (tmp_item)
        {
            m_iNextActiveSlot = slot;
        }
        else
        {
            if (!OwnerActor() && (slot == GRENADE_SLOT || slot == BINOCULAR_SLOT)) // fake for grenade
            {
                if (const PIItem grenade = GrenadeInRuck(slot))
                    Slot(slot, grenade);
            }
        }
    }
    //активный слот задействован
    else if (slot == NO_ACTIVE_SLOT || tmp_item)
    {
        PIItem active_item = ActiveItem();
        if (active_item && !bForce)
        {
            if (CHudItem* tempItem = active_item->cast_hud_item())
                tempItem->SendDeactivateItem();
            else
            {
                Msg("! Can't cast [%s] to CHudItem", active_item->object().cNameSect().c_str());
                active_item->DeactivateItem();
            }
        }
        else // in case where weapon is going to destroy
        {
            if (tmp_item)
                tmp_item->ActivateItem();

            m_iActiveSlot = slot;
        }
        m_iNextActiveSlot = slot;
    }
}

PIItem CInventory::ItemFromSlot(u16 slot) const
{
    VERIFY(NO_ACTIVE_SLOT != slot);
    if (slot < m_slots.size())
        return m_slots[slot].m_pIItem;
    return nullptr;
}

PIItem CInventory::GrenadeInSlot() const
{
    if (const PIItem item = ItemFromSlot(GRENADE_SLOT))
        return item;
    const PIItem item = ItemFromSlot(BINOCULAR_SLOT);
    return item && item->cast_grenade() ? item : nullptr;
}

bool CInventory::Action(u16 cmd, u32 flags)
{
    if (IPlayer* const player = OwnerActor())
    {
        if (cmd == kWPN_FIRE)
            player->SetShotRndSeed();
        else if (cmd == kWPN_ZOOM)
            player->SetZoomRndSeed();
    }

    if (ActiveItem() && ActiveItem()->Action(cmd, flags))
        return true;
    switch (cmd)
    {
    case kWPN_1:
    case kWPN_2:
    case kWPN_3:
    case kWPN_4:
    case kWPN_5:
    case kWPN_6:
    {
        u16 slot = u16(cmd - kWPN_1 + 1);
        if (flags & CMD_START)
        {
            ActiveWeapon(slot);
        }
    }
    break;
    case kWPN_7:
    {
        if (flags & CMD_START)
        {
            if (GetActiveSlot() == BINOCULAR_SLOT && ActiveItem())
            {
                Activate(NO_ACTIVE_SLOT);
            }
            else
            {
                Activate(BINOCULAR_SLOT);
            }
        }
    }
    break;
    case kWPN_8:
        break;
    case kARTEFACT:
    {
        if (flags & CMD_START)
        {
            if (GetActiveSlot() == ARTEFACT_SLOT && ActiveItem())
            {
                Activate(NO_ACTIVE_SLOT);
            }
            else
            {
                Activate(ARTEFACT_SLOT);
            }
        }
    }
    break;
    }

    return false;
}

void CInventory::ActiveWeapon(u16 slot)
{
    // weapon is in active slot
    if (GetActiveSlot() == slot && ActiveItem())
    {
        Activate(NO_ACTIVE_SLOT);

        return;
    }
    Activate(slot);
}

void CInventory::Update()
{
    FollowHands();

    if (m_iActiveSlot != m_iNextActiveSlot)
    {
        if (IsOfViewEntity())
        {
            if ((m_iNextActiveSlot != NO_ACTIVE_SLOT) && ItemFromSlot(m_iNextActiveSlot) &&
                !g_player_hud->allow_activation(ItemFromSlot(m_iNextActiveSlot)->cast_hud_item()))
                return;
        }
        if (ActiveItem())
        {
            CHudItem* hi = ActiveItem()->cast_hud_item();

            if (hi && !hi->IsHidden())
            {
                if (hi->GetState() == CHUDState::eIdle && hi->GetNextState() == CHUDState::eIdle)
                    hi->SendDeactivateItem();

                UpdateDropTasks();
                return;
            }
        }

        if (m_isActivatingNextGrenade)
            ActivateNextGrenade();

        if (GetNextActiveSlot() != NO_ACTIVE_SLOT)
        {
            PIItem tmp_next_active = ItemFromSlot(GetNextActiveSlot());
            if (tmp_next_active)
            {
                if (IsSlotBlocked(tmp_next_active))
                {
                    Activate(m_iActiveSlot);
                    return;
                }
                else
                {
                    tmp_next_active->ActivateItem();
                }
            }
        }

        m_iActiveSlot = GetNextActiveSlot();
    }
    else if (GetNextActiveSlot() != NO_ACTIVE_SLOT &&
        ActiveItem() &&
        ActiveItem()->cast_hud_item() &&
        ActiveItem()->cast_hud_item()->IsHidden())
    {
        ActiveItem()->ActivateItem();
    }
    UpdateDropTasks();
}

void CInventory::UpdateDropTasks()
{
    // Dropping one item may ask for another: that one waits for the next update.
    for (const ALife::_OBJECT_ID id : std::exchange(m_drop_queue, {}))
    {
        PIItem item = smart_cast<CInventoryItem*>(Level().Objects.net_Find(id));
        if (!item || item_container::carrier_of(*item) != this || !item->GetDropManual())
            continue;

        item->SetDropManual(FALSE);
        item->DenyTrade();

        // One that lies in a container is dropped by the hands too, unless it is used up and ends where it lies.
        const bool in_hands = item->Useful() && item_container::take_out(*item);
        const u16 holder = in_hands ? m_holder.holder_object().ID() : item->parent_id();
        Level().Post({ GE_OWNERSHIP_REJECT, holder, GameEvent::Release{ id } });
    }

    if (m_drop_last_frame)
    {
        m_drop_last_frame = false;
        m_holder.OnItemDropUpdate();
    }
}

void CInventory::DropLater(PIItem pIItem) { m_drop_queue.push_back(pIItem->object().ID()); }

//ищем на поясе гранату такоже типа
PIItem CInventory::Same(const PIItem pIItem, bool bSearchRuck) const
{
    return (bSearchRuck ? m_ruck : m_belt).find(pIItem->m_section_id, [&](PIItem item) { return item != pIItem; });
}

//ищем на поясе вещь для слота

PIItem CInventory::SameSlot(const u16 slot, PIItem pIItem, bool bSearchRuck) const
{
    if (slot == NO_ACTIVE_SLOT)
        return nullptr;

    for (const PIItem item : bSearchRuck ? m_ruck : m_belt)
    {
        if (item != pIItem && item->BaseSlot() == slot)
            return item;
    }

    return nullptr;
}

PIItem CInventory::GrenadeInRuck(u16 slot, const CInventoryItem* besides) const
{
    for (const PIItem item : m_ruck)
    {
        if (item != besides && item->BaseSlot() == slot && item->cast_grenade())
            return item;
    }

    return nullptr;
}

//найти в инвенторе вещь с указанным именем
PIItem CInventory::Get(const shared_str& section, bool bSearchRuck) const
{
    return (bSearchRuck ? m_ruck : m_belt).find(section, [](PIItem item) { return item->Useful(); });
}

// search both (ruck and belt)
PIItem CInventory::GetAny(const shared_str& section) const
{
    PIItem itm = Get(section, false);
    if (!itm)
        itm = Get(section, true);
    return itm;
}

template <typename Visitor>
void CInventory::ForEachQuick(const shared_str& section, Visitor&& visitor) const
{
    const shared_str& kind = item_defs()[section].quick_kind;
    const auto look_at = [&](CInventoryItem& it) {
        if (it.Def().quick_kind == kind && it.Useful())
            visitor(&it, it.Def().quick_uses);
        return false;
    };
    // In the order of item_container::find.
    const bool in_containers = item_container::looked_into();
    for (const auto* list : {&m_ruck, &m_belt})
    {
        for (const PIItem it : *list)
            look_at(*it);
        for (const PIItem it : Filled())
        {
            if (in_containers && list->contains(it))
                item_container::for_each_inside(*it, look_at);
        }
    }
}

PIItem CInventory::GetQuick(const shared_str& section) const
{
    PIItem best = nullptr;
    u32 best_uses = u32(-1);
    ForEachQuick(section, [&](PIItem it, u32 uses) {
        if (uses < best_uses)
        {
            best = it;
            best_uses = uses;
        }
    });
    return best;
}

u32 CInventory::QuickCount(const shared_str& section) const
{
    u32 count = 0;
    ForEachQuick(section, [&](PIItem, u32) { ++count; });
    return count;
}

PIItem CInventory::item(CLASS_ID cls_id) const
{
    const auto found = std::ranges::find_if(
        m_all, [&](PIItem item) { return item->object().CLS_ID == cls_id && item->Useful(); });
    return found == m_all.end() ? nullptr : *found;
}

float CInventory::TotalWeight() const
{
    if (!m_total_weight)
        m_total_weight = SumWeight();
    VERIFY2(fsimilar(*m_total_weight, SumWeight(), EPS_L), "An item weighs another amount and did not say so");
    return *m_total_weight;
}

float CInventory::SumWeight() const
{
    const float worn = rules().worn_weight;
    float weight = 0.0f;
    for (const PIItem item : m_all)
    {
        const bool isEquipped = item->CurrPlace() == eItemPlaceSlot && ItemFromSlot(item->CurrSlot()) == item;
        weight += item->Weight() * (isEquipped ? worn : 1.0f);
    }
    return weight;
}

u32 CInventory::dwfGetSameItemCount(const shared_str& section, bool SearchAll) const
{
    return SearchAll ? m_all.count(section) : m_ruck.count(section);
}

//скушать предмет
#include "xrEngine/game_object_space.h"
#include "xrScriptEngine/script_callback_ex.h"
#include "object/script_game_object.h"
#include "base/ModEvents.h"

namespace
{
const ModEvents::Event s_before_use{"before_item_use"};
}

bool CInventory::MayUse(const CInventoryItem& item) const
{
    const CGameObject* const owner = smart_cast<const CGameObject*>(GetOwner());
    return !owner || !s_before_use.heard() || s_before_use.ask(owner->lua_game_object(), item.object().lua_game_object());
}

bool CInventory::Eat(PIItem pIItem, const bool asked)
{
    //устанаовить съедобна ли вещь
    CEatableItem* pItemToEat = smart_cast<CEatableItem*>(pIItem);
    // An item already eaten stays in the inventory until its destruction arrives.
    if (!pItemToEat || pItemToEat->object().object_removed())
        return false;

    CEntityAlive* entity_alive = smart_cast<CEntityAlive*>(GetOwner());
    if (!entity_alive)
        return false;

    CInventoryOwner* IO = smart_cast<CInventoryOwner*>(entity_alive);
    if (!IO)
        return false;

    if (this != IO->m_inventory || item_container::carrier_of(*pItemToEat) != this)
        return false;

    if ((!asked && !MayUse(*pIItem)) || pItemToEat->object().object_removed() || item_container::carrier_of(*pItemToEat) != this)
        return false;

    // The intent to use, BEFORE the use. CInventory__eat below runs after the item is already
    // consumed, so its refusal cancels nothing; the item-use animations need to catch the
    // intent, play the scene and consume the item themselves at the right frame.
    {
        luabind::functor<bool> before;
        if (GEnv.ScriptEngine->functor("_G.da_before_item_use", before))
        {
            if (!before(entity_alive->lua_game_object(), smart_cast<CGameObject*>(pIItem)->lua_game_object()))
                return false;
        }
    }

    if (!pItemToEat->UseBy(entity_alive))
        return false;
    item_events::used(*entity_alive, *pIItem);

    luabind::functor<bool> funct;
    if (GEnv.ScriptEngine->functor("_G.CInventory__eat", funct))
    {
        if (!funct(entity_alive->lua_game_object(), smart_cast<CGameObject*>(pIItem)->lua_game_object()))
            return false;
    }

    IPlayer* const player = player_of(Level().CurrentEntity());
    if (player && player->carrier().m_inventory == this)
    {
        if (const auto& listener = player->body().callback(GameObject::eUseObject))
            listener(smart_cast<CGameObject*>(pIItem)->lua_game_object());

        screen::item_eaten(pItemToEat->IsUsingCondition() && pItemToEat->GetRemainingUses() < 1 && pItemToEat->CanDelete());
    }

    if (pItemToEat->Empty())
    {
        if (!pItemToEat->CanDelete())
            return false;

        pIItem->SetDropManual(true);
    }

    return true;
}

bool CInventory::InSlot(const CInventoryItem* pIItem) const
{
    if (pIItem->CurrPlace() != eItemPlaceSlot)
        return false;

    VERIFY(m_slots[pIItem->CurrSlot()].m_pIItem == pIItem);

    return true;
}

bool CInventory::InBelt(const CInventoryItem* pIItem) const { return m_belt.contains(pIItem); }
bool CInventory::InRuck(const CInventoryItem* pIItem) const { return m_ruck.contains(pIItem); }

bool CInventory::CanPutInSlot(PIItem pIItem, u16 slot_id) const
{
    if (!m_bSlotsUseful || slot_id == NO_ACTIVE_SLOT || slot_id >= m_slots.size() || m_slots[slot_id].m_bShut)
        return false;

    if (!m_holder.CanPutInSlot(pIItem, slot_id))
        return false;

    if (slot_id == HELMET_SLOT || slot_id == BACKPACK_SLOT)
    {
        const auto* outfit = smart_cast<const CCustomOutfit*>(ItemFromSlot(OUTFIT_SLOT));
        if (outfit && !(slot_id == HELMET_SLOT ? outfit->bIsHelmetAvaliable : outfit->bIsBackpackAvaliable))
            return false;
    }

    return !ItemFromSlot(slot_id);
}
//проверяет можем ли поместить вещь на пояс,
//при этом реально ничего не меняется
bool CInventory::CanPutInBelt(PIItem pIItem) const
{
    if (InBelt(pIItem))
        return false;
    if (!m_bBeltUseful)
        return false;
    if (!pIItem || !pIItem->Belt())
        return false;
    if (m_belt.size() >= BeltWidth())
        return false;

    return item_room::fits(m_belt.items(), pIItem, BeltWidth(), 1);
}
//проверяет можем ли поместить вещь в рюкзак,
//при этом реально ничего не меняется
bool CInventory::CanPutInRuck(PIItem pIItem) const
{
    if (InRuck(pIItem))
        return false;
    return true;
}

CInventoryItem* CInventory::tpfGetObjectByIndex(int iIndex) const
{
    if (iIndex >= 0 && u32(iIndex) < m_all.size())
        return m_all[iIndex];

    GEnv.ScriptEngine->script_log(LuaMessageType::Error, "invalid inventory index!");
    return nullptr;
}

CInventoryItem* CInventory::GetItemFromInventory(const shared_str& section) const
{
    return m_all.find(section, [](PIItem) { return true; });
}

bool CInventory::CanTakeItem(CInventoryItem* inventory_item) const
{
    VERIFY(inventory_item);

    if (inventory_item->object().getDestroy())
        return false;

    if (!inventory_item->CanTake())
        return false;
    VERIFY3(!m_all.contains(inventory_item), "item already exists in inventory", inventory_item->object().cName().c_str());

    return m_holder.UnlimitedWeight() || TotalWeight() + inventory_item->Weight() <= m_holder.MaxCarryWeight();
}

u32 CInventory::BeltWidth() const
{
    IPlayer* const player = OwnerActor();
    const CCustomOutfit* const outfit = player ? player->carrier().GetOutfit() : nullptr;
    return outfit ? outfit->get_artefact_count() : 0;
}

u32 CInventory::BeltMaxWidth() const
{
    return m_iMaxBelt;
}

void CInventory::AddAvailableItems(TIItemContainer& items_container, bool for_trade, bool bOverride /*= false*/) const
{
    luabind::functor<bool> available;
    const bool asked = bOverride &&
        GEnv.ScriptEngine->functor("actor_menu_inventory.CInventory_ItemAvailableToTrade", available);

    const auto add = [&](PIItem item) {
        if (!item->CanShow() || (for_trade && !item->CanTrade()))
            return;
        if (asked && !available(m_holder.holder_object().lua_game_object(), item->cast_game_object()->lua_game_object()))
            return;
        if (bOverride && !item_events::may_lend(m_holder.holder_object(), *item))
            return;
        items_container.push_back(item);
    };

    std::ranges::for_each(m_ruck, add);
    if (m_bBeltUseful)
        std::ranges::for_each(m_belt, add);
    if (m_bSlotsUseful)
    {
        for (u16 slot = FirstSlot(); slot <= LastSlot(); ++slot)
        {
            if (const PIItem item = ItemFromSlot(slot); item && !SlotIsPersistent(slot))
                add(item);
        }
    }
}

void CInventory::InvalidateState() noexcept
{
    // Creatures change what they hold in jobs that run beside one another.
    static std::atomic<u32> last{};
    do
        m_revision = last.fetch_add(1, std::memory_order_relaxed) + 1;
    while (!m_revision);
    InvalidateWeight();
}

const TIItemContainer& CInventory::Filled() const
{
    if (m_filled_revision != m_revision)
    {
        m_filled_revision = m_revision;
        m_filled.clear();
        std::ranges::copy_if(m_all, std::back_inserter(m_filled),
            [](const PIItem item) { return !item_container::contents(*item).empty(); });
    }
    return m_filled;
}

int CInventory::Rounds(const shared_str& section, bool belt_only) const
{
    if (m_rounds_revision != m_revision)
    {
        m_rounds_revision = m_revision;
        m_rounds.clear();
    }
    for (const CountedRounds& counted : m_rounds)
        if (counted.section == section && counted.belt_only == belt_only)
            return counted.count;

    int count = 0;
    const auto add = [&count](const CInventoryItem* item) {
        if (const auto* box = smart_cast<const CWeaponAmmo*>(item))
            count += box->m_boxCurr;
    };
    m_belt.for_each(section, add);
    if (!belt_only)
        m_ruck.for_each(section, add);
    m_rounds.push_back({ section, belt_only, count });
    return count;
}

void CInventory::Items_SetCurrentEntityHud(bool current_entity)
{
    for (const PIItem item : m_all)
    {
        if (CWeapon* pWeapon = smart_cast<CWeapon*>(item))
        {
            pWeapon->InitAddons();
            pWeapon->UpdateAddonsVisibility();
        }
    }
};

const hands::Director* CInventory::Hands() const
{
    return OwnerActor() ? player_hands() : nullptr;
}

void CInventory::FollowHands()
{
    const hands::Director* const hands = Hands();
    if (!hands || hands->revision() == m_hands_seen || !OwnerActor()->body().g_Alive())
        return;
    m_hands_seen = hands->revision();
    LowerShutSlot(hands->at_once());
    RaisePrevSlot();
}

void CInventory::RaisePrevSlot()
{
    const u16 PrevActiveSlot = GetPrevActiveSlot();
    if (PrevActiveSlot == NO_ACTIVE_SLOT)
        return;
    if (GetNextActiveSlot() == NO_ACTIVE_SLOT)
    {
        PIItem prev_active_item = ItemFromSlot(PrevActiveSlot);
        if (prev_active_item && !IsSlotBlocked(prev_active_item) && m_slots[PrevActiveSlot].CanBeActivated())
        {
            Activate(PrevActiveSlot);
            SetPrevActiveSlot(NO_ACTIVE_SLOT);
        }
    }
    else if (GetActiveSlot() == NO_ACTIVE_SLOT)
        SetPrevActiveSlot(NO_ACTIVE_SLOT); // another one was called for meanwhile, and it is on its way
}

void CInventory::LowerShutSlot(bool at_once)
{
    const auto shut = [this](u16 slot) -> PIItem
    {
        const PIItem item = slot != NO_ACTIVE_SLOT ? ItemFromSlot(slot) : nullptr;
        return item && (IsSlotBlocked(item) || !m_slots[slot].CanBeActivated()) ? item : nullptr;
    };

    const u16 active = GetActiveSlot(), next = GetNextActiveSlot();
    const PIItem item = shut(active);
    if (item && !m_lowering)
    {
        item->DiscardState();
        Activate(NO_ACTIVE_SLOT);
        SetPrevActiveSlot(active);
    }
    else if (!item && shut(next))
    {
        Activate(NO_ACTIVE_SLOT);
        SetPrevActiveSlot(next);
    }
    m_lowering = item != nullptr;

    if (CHudItem* const hud_item = item && at_once ? item->cast_hud_item() : nullptr)
        hud_item->SwitchState(CHUDState::eHidden);
}

bool CInventory::IsSlotBlocked(PIItem const iitem) const
{
    VERIFY(iitem);
    // An item flagged ignore_slots_blocked is no weapon: it is raised where weapons are kept away, and stays up there.
    if (iitem->IgnoresSlotsBlocked())
        return false;
    const hands::Director* const hands = Hands();
    return hands && hands->is_shut(iitem->BaseSlot());
}
