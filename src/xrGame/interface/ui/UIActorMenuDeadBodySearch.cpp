#include "StdAfx.h"
#include "interface/ui/UIActorMenu.h"
#include "interface/ui/UIWeightBar.h"
#include "interface/ui/UIDragDropListEx.h"
#include "interface/ui/UICharacterInfo.h"
#include "xrUICore/Buttons/UI3tButton.h"
#include "interface/ui/UICellItem.h"
#include "interface/ui/UICellItemFactory.h"
#include "xrUICore/Windows/UIFrameLineWnd.h"
#include "base/xrMessages.h"
#include "alife/alife_registry_wrappers.h"
#include "object/GameObject.h"
#include "item/InventoryOwner.h"
#include "item/Inventory.h"
#include "item/inventory_item.h"
#include "item/InventoryBox.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "xrScriptEngine/script_callback_ex.h"
#include "alife/alife_registry_wrapper.h"
#include "item/attachment_owner.h"
#include "base/game_event.h"
#include "base/known_infos.h"
#include "object/Level.h"
#include "object/script_game_object.h"
#include "interface/ui/UIActorMenuTools.h"
#include "xrEngine/ObjectRef.h"
#include "base/inventory_space.h"
#include "xrUICore/Windows/UIWindow.h"

void move_item_from_to(u16 from_id, u16 to_id, u16 what_id)
{
    Level().Post({ GE_TRADE_SELL, from_id, GameEvent::Release{ what_id } });

    //другому инвентарю - взять вещь
    Level().Post({ GE_TRADE_BUY, to_id, GameEvent::Object{ what_id } });
}

bool move_item_check(PIItem itm, CInventoryOwner* from, CInventoryOwner* to, bool weight_check)
{
    if (weight_check)
    {
        float invWeight = to->inventory().TotalWeight();
        float maxWeight = to->MaxCarryWeight();
        float itmWeight = itm->Weight();
        if (invWeight + itmWeight >= maxWeight)
        {
            return false;
        }
    }
    move_item_from_to(from->object_id(), to->object_id(), itm->object_id());
    return true;
}

// -------------------------------------------------------------------------------------------------

void CUIActorMenu::InitDeadBodySearchMode()
{
    ShowIfExist(m_pSearchLootWnd, true);
    m_pLists[eSearchLootBagList]->Show(true);
    m_pLists[eSearchLootActorBagList]->Show(true);
    ShowIfExist(m_LeftBackground, true);
    m_PartnerWeightBar->Show(true);
    m_takeall_button->Show(true);
    GetModeSpecificPartnerInfo(mmDeadBodySearch)->Show(nullptr != m_pPartnerInvOwner);

    auto partnerIcon = m_SearchLootPartnerCharacterInfo->GetParent();
    if (partnerIcon != this)
        partnerIcon->Show(false);

    InitInventoryContents(m_pLists[eSearchLootActorBagList],
        m_pLists[eSearchLootActorBagList] != m_pLists[eInventoryBagList]);

    TIItemContainer items_list;
    if (m_pPartnerInvOwner)
    {
        m_pPartnerInvOwner->inventory().AddAvailableItems(items_list, false, m_pPartnerInvOwner->is_alive());
        UpdatePartnerBag();
    }
    else
    {
        VERIFY(m_pInvBox);
        m_pInvBox->set_in_use(true);
        m_pInvBox->AddAvailableItems(items_list);
    }

    inventory_tools::sort_items(items_list);

    TIItemContainer::iterator it = items_list.begin();
    TIItemContainer::iterator it_e = items_list.end();
    for (; it != it_e; ++it)
    {
        CUICellItem* itm = create_cell_item(*it);
        m_pLists[eSearchLootBagList]->SetItem(itm);
    }

    CBaseMonster* monster = smart_cast<CBaseMonster*>(m_pPartnerInvOwner);

    // only for partner, box = no, monster = no
    if (m_pPartnerInvOwner && !monster && !m_pPartnerInvOwner->is_alive())
    {
        CInfoPortionWrapper known_info_registry;
        known_info_registry.registry().init(m_pPartnerInvOwner->object_id());
        KnownInfos& known_infos = known_info_registry.registry().objects();

        for (const shared_str& info_id : known_infos)
        {
            Level().Post({ GE_INFO_TRANSFER, m_pActorInvOwner->object_id(), GameEvent::Info{ info_id, true } });
        }
        known_infos.Clear();
    }
    UpdateDeadBodyBag();
}

void CUIActorMenu::DeInitDeadBodySearchMode() const
{
    ShowIfExist(m_pSearchLootWnd, false);
    m_pLists[eSearchLootBagList]->Show(false);
    m_pLists[eSearchLootActorBagList]->Show(false);
    GetModeSpecificPartnerInfo(mmDeadBodySearch)->Show(false);
    ShowIfExist(m_LeftBackground, false);
    m_PartnerWeightBar->Show(false);
    m_takeall_button->Show(false);

    if (m_pInvBox)
    {
        m_pInvBox->set_in_use(false);
    }
}

bool CUIActorMenu::ToDeadBodyBag(CUICellItem* itm, bool b_use_cursor_pos)
{
    if (m_pPartnerInvOwner)
    {
        if (!m_pPartnerInvOwner->deadbody_can_take_status())
        {
            return false;
        }
    }
    else // box
    {
        if (!m_pInvBox->can_take())
        {
            return false;
        }
    }
    PIItem quest_item = itm->item();
    if (quest_item->IsQuestItem())
        return false;
    if (m_pPartnerInvOwner && m_pPartnerInvOwner->is_alive())
    {
        luabind::functor<bool> can_move_to_partner;
        if (GEnv.ScriptEngine->functor("actor_menu_inventory.CUIActorMenu_CanMoveToPartner", can_move_to_partner))
        {
            const float item_weight = quest_item->Weight();
            const float partner_weight = m_pPartnerInvOwner->inventory().TotalWeight();
            const float partner_max_weight = m_pPartnerInvOwner->MaxCarryWeight();
            if (!can_move_to_partner(m_pPartnerInvOwner->cast_game_object()->lua_game_object(),
                    quest_item->object().lua_game_object(), 0, 0, item_weight, partner_weight, partner_max_weight))
                return false;
        }
    }
    if (!m_pPartnerInvOwner)
    {
        luabind::functor<bool> can_take;
        if (GEnv.ScriptEngine->functor("_G.CInventoryBox_CanTake", can_take) &&
            !can_take(m_pInvBox->lua_game_object(), quest_item->object().lua_game_object()))
            return false;
    }

    CUIDragDropListEx* old_owner = itm->OwnerList();
    CUIDragDropListEx* new_owner = nullptr;

    if (b_use_cursor_pos)
    {
        new_owner = CUIDragDropListEx::m_drag_item->BackList();
        VERIFY(new_owner == m_pLists[eSearchLootBagList]);
    }
    else
        new_owner = m_pLists[eSearchLootBagList];

    CUICellItem* i = old_owner->RemoveItem(itm, (old_owner == new_owner));

    if (b_use_cursor_pos)
        new_owner->SetItem(i, old_owner->GetDragItemPosition());
    else
        new_owner->SetItem(i);

    PIItem iitem = i->item();

    if (m_pPartnerInvOwner)
    {
        move_item_from_to(m_pActorInvOwner->object_id(), m_pPartnerInvOwner->object_id(), iitem->object_id());
    }
    else // box
    {
        move_item_from_to(m_pActorInvOwner->object_id(), m_pInvBox->ID(), iitem->object_id());
    }

    UpdateDeadBodyBag();
    return true;
}

void CUIActorMenu::UpdateDeadBodyBag()
{
    const float total = CalcItemsWeight(m_pLists[eSearchLootBagList]);
    m_PartnerWeightBar->UpdateData(total);
}

// A bulk move takes what the grid shows: everything, or under a filter only the matching items.
static void finish_bulk_move(CUIDragDropListEx* list, const xr_vector<CUICellItem*>& moved)
{
    if (list->HasCellFilter())
        list->DestroyItems(moved);
    else
        list->ClearAll(true);
}

void CUIActorMenu::TakeAllFromPartner(CUIWindow* w, void* d)
{
    VERIFY(m_pActorInvOwner);
    if (!m_pPartnerInvOwner)
    {
        if (m_pInvBox)
        {
            TakeAllFromInventoryBox();
        }
        return;
    }

    CUIDragDropListEx* list = m_pLists[eSearchLootBagList];
    const xr_vector<CUICellItem*> cells = list->GetShownItems();
    for (CUICellItem* ci : cells)
    {
        for (u32 j = 0; j < ci->ChildsCount(); ++j)
        {
            PIItem j_item = ci->Child(j)->item();
            move_item_check(j_item, m_pPartnerInvOwner, m_pActorInvOwner, false);
        }
        PIItem item = ci->item();
        move_item_check(item, m_pPartnerInvOwner, m_pActorInvOwner, false);
    } // for i
    SetCurrentItem(nullptr);
    finish_bulk_move(list, cells);
}

void CUIActorMenu::StoreAllToPartner(CUIWindow* w, void* d)
{
    VERIFY(m_pActorInvOwner);
    if (!m_pPartnerInvOwner)
    {
        if (m_pInvBox)
        {
            StoreAllToInventoryBox();
        }
        return;
    }

    CUIDragDropListEx* list = m_pLists[eInventoryBagList];
    const xr_vector<CUICellItem*> cells = list->GetShownItems();
    for (CUICellItem* ci : cells)
    {
        for (u32 j = 0; j < ci->ChildsCount(); ++j)
        {
            PIItem j_item = ci->Child(j)->item();
            move_item_check(j_item, m_pActorInvOwner, m_pPartnerInvOwner, false);
        }
        PIItem item = ci->item();
        move_item_check(item, m_pActorInvOwner, m_pPartnerInvOwner, false);
    } // for i
    SetCurrentItem(nullptr);
    finish_bulk_move(list, cells);
}

void CUIActorMenu::TakeAllFromInventoryBox()
{
    u16 actor_id = m_pActorInvOwner->object_id();

    CUIDragDropListEx* list = m_pLists[eSearchLootBagList];
    const xr_vector<CUICellItem*> cells = list->GetShownItems();
    for (CUICellItem* ci : cells)
    {
        for (u32 j = 0; j < ci->ChildsCount(); ++j)
        {
            PIItem j_item = ci->Child(j)->item();
            move_item_from_to(m_pInvBox->ID(), actor_id, j_item->object_id());
        }

        PIItem item = ci->item();
        move_item_from_to(m_pInvBox->ID(), actor_id, item->object_id());
    } // for i
    SetCurrentItem(nullptr);
    finish_bulk_move(list, cells);
}

void CUIActorMenu::StoreAllToInventoryBox()
{
    u16 actor_id = m_pActorInvOwner->object_id();

    CUIDragDropListEx* list = m_pLists[eInventoryBagList];
    const xr_vector<CUICellItem*> cells = list->GetShownItems();
    for (CUICellItem* ci : cells)
    {
        for (u32 j = 0; j < ci->ChildsCount(); ++j)
        {
            PIItem j_item = ci->Child(j)->item();
            move_item_from_to(actor_id, m_pInvBox->ID(), j_item->object_id());
        }
        PIItem item = ci->item();
        move_item_from_to(actor_id, m_pInvBox->ID(), item->object_id());
    }
    SetCurrentItem(nullptr);
    finish_bulk_move(list, cells);
}
