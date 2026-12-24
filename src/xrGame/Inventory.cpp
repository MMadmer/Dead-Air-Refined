#include "pch_script.h"
#include "Inventory.h"
#include "inventory_holder.h"
#include "Actor.h"
#include "CustomOutfit.h"
#include "trade.h"
#include "Weapon.h"
#include "WeaponAmmo.h"
#include "Grenade.h"

#include "ui/UIInventoryUtilities.h"
#include "ui/UIActorMenu.h"

#include "eatable_item.h"
#include "xrScriptEngine/script_engine.hpp"
#include "xrMessages.h"
#include "xrEngine/xr_level_controller.h"
#include "Level.h"
#include "ai_space.h"
#include "EntityCondition.h"
#include "game_base_space.h"
#include "GameUI.h"
#include "clsid_game.h"
#include "static_cast_checked.hpp"
#include "player_hud.h"

using namespace InventoryUtilities;

// what to block
u16 INV_STATE_BLOCK_ALL = 0xffff;
u16 INV_STATE_LADDER = INV_STATE_BLOCK_ALL;
u16 INV_STATE_CAR = INV_STATE_LADDER;
u16 INV_STATE_INV_WND = INV_STATE_BLOCK_ALL;
u16 INV_STATE_BUY_MENU = INV_STATE_BLOCK_ALL;
int g_auto_ammo_unload = 0;

CInventory::CInventory(IInventoryHolder& holder)
    : m_isActivatingNextGrenade(false), m_slots(rules().slots), m_iLastSlot(u16(m_slots.size() - 1)), m_holder(holder),
      m_fMaxWeight(rules().max_weight), m_iMaxBelt(rules().max_belt), m_blocked_slots(m_slots.size())
{
    InvalidateState();
}

CInventory::~CInventory() {}

CInventoryOwner* CInventory::GetOwner() const { return m_holder.holder_character(); }
CActor* CInventory::OwnerActor() const { return smart_cast<CActor*>(GetOwner()); }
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
#ifdef DEBUG
        if (!result)
            Msg("cant put in belt item %s", pIItem->object().cName().c_str());
#endif

        break;
    case eItemPlaceRuck:
        result = Ruck(pIItem, strict_placement);
        if (!result)
            pIItem->m_ItemCurrPlace.type = eItemPlaceUndefined;
#ifdef DEBUG
        if (!result)
            Msg("cant put in ruck item %s", pIItem->object().cName().c_str());
#endif

        break;
    case eItemPlaceSlot:
        result = Slot(pIItem->m_ItemCurrPlace.slot_id, pIItem, bNotActivate, strict_placement);
        if (!result)
            pIItem->m_ItemCurrPlace.type = eItemPlaceUndefined;
#ifdef DEBUG
        if (!result)
            Msg("cant slot in slot item %s", pIItem->object().cName().c_str());
#endif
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

    if (CGameUI* ui = CurrentGameUI())
    {
        const CUIActorMenu& menu = ui->GetActorMenu();
        if (IsOfViewEntity() || (menu.GetMenuMode() == mmDeadBodySearch && menu.Searched() == &m_holder))
            ui->OnInventoryAction(pIItem, GE_OWNERSHIP_TAKE);
    }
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
            const CActor* pActor = OwnerActor();
            if (!pActor || pActor->g_Alive())
            {
                if (just_before_destroy)
                {
#ifdef DEBUG
                    Msg("---DropItem activating slot [-1], forced, Frame[%d]", Device.dwFrame);
#endif // #ifdef DEBUG
                    Activate(NO_ACTIVE_SLOT, true);
                }
                else
                {
#ifdef DEBUG
                    Msg("---DropItem activating slot [-1], Frame[%d]", Device.dwFrame);
#endif // #ifdef DEBUG
                    Activate(NO_ACTIVE_SLOT);
                }
            }
        }
        m_slots[pIItem->CurrSlot()].m_pIItem = nullptr;
        pIItem->object().processing_deactivate();
    }
    break;
    default: NODEFAULT;
    };
    if (!m_all.erase(pIItem))
        Msg("! CInventory::Drop item not found in inventory!!!");

    pIItem->m_pInventory = nullptr;
    InvalidateState();

    m_holder.OnItemDrop(pIItem, just_before_destroy);
    m_drop_last_frame = true;

    if (CurrentGameUI() && IsOfViewEntity())
        CurrentGameUI()->OnInventoryAction(pIItem, GE_OWNERSHIP_REJECT);

    pObj->H_SetParent(nullptr, dont_create_shell);
    return true;
}

void CInventory::net_Relcase(IGameObject* object)
{
    PIItem pIItem = smart_cast<CInventoryItem*>(object);
    if (!pIItem || pIItem->m_pInventory != this)
        return;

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

    if (slot_id == NO_ACTIVE_SLOT || slot_id >= m_slots.size())
        return false;

    if (ItemFromSlot(slot_id) == pIItem)
        return false;

    if (!strict_placement && !CanPutInSlot(pIItem, slot_id))
    {

        return false;
    }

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
#ifdef DEBUG
        Msg("---To Slot: activating slot [%d], Frame[%d]", slot_id, Device.dwFrame);
#endif // #ifdef DEBUG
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
    std::sort(candidates.begin(), candidates.end(), GreaterRoomInRuck);

    TIItemContainer packed;
    TIItemContainer overflow;
    const u32 width = BeltWidth();

    for (PIItem item : candidates)
    {
        if (width && packed.size() < width && FreeRoom_inBelt(packed, item, width, 1))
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
#ifdef DEBUG
#endif
        return;
    }

    R_ASSERT2(slot <= LastSlot(), make_string("wrong slot number. Slot = %d, LastSlot() = %d", slot, LastSlot()).c_str());

    if (slot != NO_ACTIVE_SLOT && !m_slots[slot].CanBeActivated())
        return;

#ifdef DEBUG
#endif // #ifdef DEBUG

    //активный слот не выбран
    if (GetActiveSlot() == NO_ACTIVE_SLOT)
    {
        if (tmp_item)
        {
            m_iNextActiveSlot = slot;
        }
        else
        {
            if (!OwnerActor() && slot == GRENADE_SLOT) // fake for grenade
            {
                PIItem gr = SameSlot(GRENADE_SLOT, nullptr, true);
                if (gr)
                    Slot(GRENADE_SLOT, gr);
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

#ifdef DEBUG
#endif // #ifdef DEBUG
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

void CInventory::SendActionEvent(u16 cmd, u32 flags)
{
    CActor* pActor = OwnerActor();
    if (!pActor)
        return;

    NET_Packet P;
    pActor->u_EventGen(P, GE_INV_ACTION, pActor->ID());
    P.w_u16(cmd);
    P.w_u32(flags);
    P.w_s32(pActor->GetZoomRndSeed());
    P.w_s32(pActor->GetShotRndSeed());
    pActor->u_EventSend(P);
};

bool CInventory::Action(u16 cmd, u32 flags)
{
    CActor* pActor = OwnerActor();

    if (pActor)
    {
        switch (cmd)
        {
        case kWPN_FIRE: { pActor->SetShotRndSeed();
        }
        break;
        case kWPN_ZOOM: { pActor->SetZoomRndSeed();
        }
        break;
        };
    };

    if (ActiveItem() && ActiveItem()->Action(cmd, flags))
        return true;
    bool b_send_event = false;
    switch (cmd)
    {
    case kWPN_1:
    case kWPN_2:
    case kWPN_3:
    case kWPN_4:
    case kWPN_5:
    case kWPN_6:
    {
        b_send_event = true;

        u16 slot = u16(cmd - kWPN_1 + 1);
        if (flags & CMD_START)
        {
            ActiveWeapon(slot);
        }
    }
    break;
    case kWPN_7:
    {
        b_send_event = true;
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
        b_send_event = true;
        break;
    case kARTEFACT:
    {
        b_send_event = true;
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
        if (!item || item->m_pInventory != this || !item->GetDropManual())
            continue;

        item->SetDropManual(FALSE);
        item->DenyTrade();

        NET_Packet P;
        CGameObject::u_EventGen(P, GE_OWNERSHIP_REJECT, item->parent_id());
        P.w_u16(id);
        CGameObject::u_EventSend(P);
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
    for (const auto* list : {&m_belt, &m_ruck})
    {
        for (PIItem it : *list)
        {
            if (it->Def().quick_kind == kind && it->Useful())
                visitor(it, it->Def().quick_uses);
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
    constexpr float equippedWeightFactor = 0.3f;

    float weight = 0.0f;
    for (const PIItem item : m_all)
    {
        const bool isEquipped = item->CurrPlace() == eItemPlaceSlot && ItemFromSlot(item->CurrSlot()) == item;
        weight += item->Weight() * (isEquipped ? equippedWeightFactor : 1.0f);
    }
    return weight;
}

u32 CInventory::dwfGetSameItemCount(const shared_str& section, bool SearchAll) const
{
    return SearchAll ? m_all.count(section) : m_ruck.count(section);
}

//скушать предмет
#include "game_object_space.h"
#include "xrScriptEngine/script_callback_ex.h"
#include "script_game_object.h"
bool CInventory::Eat(PIItem pIItem)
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

    CInventory* pInventory = pItemToEat->m_pInventory;
    if (!pInventory || pInventory != this)
        return false;
    if (pInventory != IO->m_inventory)
        return false;
    if (pItemToEat->object().H_Parent()->ID() != entity_alive->ID())
        return false;

    // The intent to use, BEFORE the use. CInventory__eat below runs after the item is already
    // consumed, so its refusal cancels nothing; the item-use animations need to catch the
    // intent, play the scene and consume the item themselves at the right frame.
    {
        luabind::functor<bool> before;
        if (GEnv.ScriptEngine->functor("_G.da_before_item_use", before))
        {
            if (!before(smart_cast<CGameObject*>(pItemToEat->object().H_Parent())->lua_game_object(),
                    smart_cast<CGameObject*>(pIItem)->lua_game_object()))
                return false;
        }
    }

    if (!pItemToEat->UseBy(entity_alive))
        return false;

#ifdef MP_LOGGING
    Msg("--- Actor [%d] use or eat [%d][%s]", entity_alive->ID(), pItemToEat->object().ID(),
        pItemToEat->object().cNameSect().c_str());
#endif // MP_LOGGING

    luabind::functor<bool> funct;
    if (GEnv.ScriptEngine->functor("_G.CInventory__eat", funct))
    {
        if (!funct(smart_cast<CGameObject*>(pItemToEat->object().H_Parent())->lua_game_object(), smart_cast<CGameObject*>(pIItem)->lua_game_object()))
            return false;
    }

    CActor* pActor = smart_cast<CActor*>(Level().CurrentEntity());
    if (pActor && pActor->m_inventory == this)
    {
        pActor->callback(GameObject::eUseObject)(smart_cast<CGameObject*>(pIItem)->lua_game_object());

        if (pItemToEat->IsUsingCondition() && pItemToEat->GetRemainingUses() < 1 && pItemToEat->CanDelete())
            CurrentGameUI()->GetActorMenu().RefreshCurrentItemCell();

        CurrentGameUI()->GetActorMenu().SetCurrentItem(nullptr);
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
    if (!m_bSlotsUseful || slot_id == NO_ACTIVE_SLOT || slot_id >= m_slots.size())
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

    return FreeRoom_inBelt(m_belt.items(), pIItem, BeltWidth(), 1);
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
    CActor* pActor = OwnerActor();
    if (pActor)
    {
        CCustomOutfit* outfit = pActor->GetOutfit();
        if (outfit)
        {
            return outfit->get_artefact_count();
        }
    }
    return 0; // m_iMaxBelt;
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
    static u32 last;
    if (!++last)
        ++last;
    m_revision = last;
    InvalidateWeight();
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

// call this only via Actor()->SetWeaponHideState()
void CInventory::SetSlotsBlocked(u16 mask, bool bBlock)
{

    for (u16 i = FirstSlot(), ie = LastSlot(); i <= ie; ++i)
    {
        if (mask & (1 << i))
        {
            if (bBlock)
                BlockSlot(i);
            else
                UnblockSlot(i);
        }
    }

    if (bBlock)
    {
        TryDeactivateActiveSlot();
    }
    else
    {
        TryActivatePrevSlot();
    }
}

void CInventory::TryActivatePrevSlot()
{
    u16 ActiveSlot = GetActiveSlot();
    u16 PrevActiveSlot = GetPrevActiveSlot();
    u16 NextActiveSlot = GetNextActiveSlot();
    if (((ActiveSlot == NO_ACTIVE_SLOT) || (NextActiveSlot == NO_ACTIVE_SLOT)) && (PrevActiveSlot != NO_ACTIVE_SLOT))
    {
        PIItem prev_active_item = ItemFromSlot(PrevActiveSlot);
        if (prev_active_item && !IsSlotBlocked(prev_active_item) && m_slots[PrevActiveSlot].CanBeActivated())
        {
            Msg("Set slots blocked: activating prev slot [%d], Frame[%d]", PrevActiveSlot, Device.dwFrame);
            Activate(PrevActiveSlot);
            SetPrevActiveSlot(NO_ACTIVE_SLOT);
        }
    }
}

void CInventory::TryDeactivateActiveSlot()
{
    u16 ActiveSlot = GetActiveSlot();
    u16 NextActiveSlot = GetNextActiveSlot();

    if ((ActiveSlot == NO_ACTIVE_SLOT) && (NextActiveSlot == NO_ACTIVE_SLOT))
        return;

    PIItem active_item = (ActiveSlot != NO_ACTIVE_SLOT) ? ItemFromSlot(ActiveSlot) : nullptr;
    PIItem next_active_item = (NextActiveSlot != NO_ACTIVE_SLOT) ? ItemFromSlot(NextActiveSlot) : nullptr;

    if (active_item && (IsSlotBlocked(active_item) || !m_slots[ActiveSlot].CanBeActivated()))
    {
        Msg("Set slots blocked: activating slot [-1], Frame[%d]", Device.dwFrame);
        ItemFromSlot(ActiveSlot)->DiscardState();
        Activate(NO_ACTIVE_SLOT);
        SetPrevActiveSlot(ActiveSlot);
    }
    else if (next_active_item && (IsSlotBlocked(next_active_item) || !m_slots[NextActiveSlot].CanBeActivated()))
    {
        Activate(NO_ACTIVE_SLOT);
        SetPrevActiveSlot(NextActiveSlot);
    }
}

// The slot id comes from item config and indexes a fixed array; out of range is refused.
void CInventory::BlockSlot(u16 slot_id)
{
    if (slot_id >= m_blocked_slots.size())
        return;

    ++m_blocked_slots[slot_id];

    VERIFY2(m_blocked_slots[slot_id] < 5, make_string("blocked slot [%d] overflow").c_str());
}

void CInventory::UnblockSlot(u16 slot_id)
{
    if (slot_id >= m_blocked_slots.size() || m_blocked_slots[slot_id] == 0)
        return;

    --m_blocked_slots[slot_id];
}

void CInventory::UnblockAllSlots()
{
    for (u8& count : m_blocked_slots)
        count = 0;
    TryActivatePrevSlot();
}

bool CInventory::IsSlotBlocked(u16 slot_id) const
{
    if (slot_id >= m_blocked_slots.size())
        return false;
    return m_blocked_slots[slot_id] > 0;
}

bool CInventory::IsSlotBlocked(PIItem const iitem) const
{
    VERIFY(iitem);
    // An item flagged ignore_slots_blocked (the 3D PDA presenter - not a weapon) treats a
    // blocked slot as free FOR ITSELF: it can be raised inside no-weapon zones and is not
    // force-holstered on entering one. The per-slot counters stay untouched, so every real
    // weapon still obeys the zone, and the zone's own prev-slot restore keeps working.
    if (iitem->IgnoresSlotsBlocked())
        return false;
    return IsSlotBlocked(iitem->BaseSlot());
}
