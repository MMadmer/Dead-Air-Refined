#include "pch_script.h"
#include "interface/ui/UIActorMenu.h"
#include "interface/ui/UITradeBar.h"
#include "interface/ui/UIWeightBar.h"
#include "xrUICore/Buttons/UI3tButton.h"
#include "interface/ui/UIDragDropListEx.h"
#include "interface/ui/UIDragDropReferenceList.h"
#include "interface/ui/UICharacterInfo.h"
#include "xrUICore/Windows/UIFrameLineWnd.h"
#include "interface/ui/UICellItem.h"
#include "interface/ui/UICellItemFactory.h"
#include "item/InventoryOwner.h"
#include "item/Inventory.h"
#include "creature/trade_session.h"
#include "base/trade_terms.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "xrScriptEngine/script_engine.hpp"
#include "interface/GameUI.h"
#include "interface/ui/UITalkWnd.h"
#include "item/attachment_owner.h"
#include "object/GameObject.h"
#include "item/inventory_item.h"
#include "interface/ui/UIActorMenuTools.h"
#include "item/WeaponAmmo.h"
#include "xrEngine/ObjectRef.h"
#include "base/character_definitions.h"
#include "base/inventory_space.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/Windows/UIWindow.h"

void CUIActorMenu::InitTradeMode()
{
    // The backpack comes out to trade out of, the same as for the inventory - but the window
    // does NOT wait for the scene the way the inventory key does. Trading is a conversation
    // the partner is standing in the middle of; the hands catch up behind the open window,
    // which is what dar_instant_inventory does for the inventory and what trade does always.
    // The script only starts the scene here: the window is shown by whoever asked for the
    // mode, so the script must not open one itself.
    //
    // Here rather than in CGameUI::StartTrade because that is only one of the two ways in:
    // the game's own dialogs call CScriptGameObject::StartTrade, which sets the mode itself.
    // SetMenuMode only reaches this function when the mode actually changes, so re-showing a
    // menu already in trade does not start the scene again.
    luabind::functor<bool> before;
    if (GEnv.ScriptEngine->functor("_G.da_before_trade", before))
        before();

    ShowIfExist(m_pTradeWnd, true);
    m_pLists[eInventoryBagList]->Show(false);
    GetModeSpecificPartnerInfo(mmTrade)->Show(true);
    ShowIfExist(m_pQuickSlot, true);

    m_pLists[eTradeActorBagList]->Show(true);
    m_pLists[eTradeActorList]->Show(true);
    m_pLists[eTradePartnerBagList]->Show(true);
    m_pLists[eTradePartnerList]->Show(true);

    m_ActorTradeBar->Show(true);
    m_PartnerTradeBar->Show(true);
    ShowIfExist(m_LeftBackground, true);

    m_PartnerWeightBar->Show(true);
    VERIFY(m_pPartnerInvOwner);
    const bool barter_mode = m_pPartnerInvOwner->Character().barter;
    ShowIfExist(m_trade_button, barter_mode);
    ShowIfExist(m_trade_buy_button, !barter_mode);
    ShowIfExist(m_trade_sell_button, !barter_mode);
    m_PartnerMoney->Show(!barter_mode);

    m_pPartnerInvOwner->StartTrading();

    InitInventoryContents(m_pLists[eTradeActorBagList],
        m_pLists[eSearchLootActorBagList] != m_pLists[eInventoryBagList]);
    InitPartnerInventoryContents();

    m_trade = std::make_shared<TradeSession>(*m_pPartnerInvOwner, *m_pActorInvOwner);

    UpdatePrices();
}
bool is_item_in_list(CUIDragDropListEx* pList, PIItem item)
{
    for (u16 i = 0; i < pList->ItemsCount(); i++)
    {
        CUICellItem* cell_item = pList->GetItemIdx(i);
        for (u16 k = 0; k < cell_item->ChildsCount(); k++)
        {
            CUICellItem* inv_cell_item = cell_item->Child(k);
            if (inv_cell_item->item() == item)
                return true;
        }
        if (cell_item->item() == item)
            return true;
    }
    return false;
}

void CUIActorMenu::InitPartnerInventoryContents()
{
    m_pLists[eTradePartnerBagList]->ClearAll(true);

    TIItemContainer items_list;
    m_pPartnerInvOwner->inventory().AddAvailableItems(items_list, true);
    inventory_tools::sort_items(items_list);

    TIItemContainer::iterator itb = items_list.begin();
    TIItemContainer::iterator ite = items_list.end();
    for (; itb != ite; ++itb)
    {
        if (!is_item_in_list(m_pLists[eTradePartnerList], *itb))
        {
            CUICellItem* itm = create_cell_item(*itb);
            m_pLists[eTradePartnerBagList]->SetItem(itm);
        }
    }
    m_trade_partner_inventory_state = m_pPartnerInvOwner->inventory().Revision();
}

void CUIActorMenu::ColorizeItem(CUICellItem* itm, bool colorize)
{
    if (colorize)
    {
        itm->SetTextureColor(color_rgba(255, 100, 100, 255));
    }
    else
    {
        itm->SetTextureColor(color_rgba(255, 255, 255, 255));
    }
}

void CUIActorMenu::DeInitTradeMode()
{
    m_trade.reset();
    if (m_pPartnerInvOwner)
    {
        m_pPartnerInvOwner->StopTrading();
    }

    ShowIfExist(m_pTradeWnd, false);
    m_pLists[eInventoryBagList]->Show(true);
    GetModeSpecificPartnerInfo(mmTrade)->Show(false);
    m_PartnerMoney->Show(false);

    m_pLists[eTradeActorBagList]->Show(false);
    m_pLists[eTradeActorList]->Show(false);
    m_pLists[eTradePartnerBagList]->Show(false);
    m_pLists[eTradePartnerList]->Show(false);

    m_ActorTradeBar->Show(false);
    m_PartnerTradeBar->Show(false);
    ShowIfExist(m_LeftBackground, false);

    m_PartnerWeightBar->Show(false);
    ShowIfExist(m_trade_button, false);
    ShowIfExist(m_trade_buy_button, false);
    ShowIfExist(m_trade_sell_button, false);

    if (!CurrentGameUI())
        return;

    if (CurrentGameUI())
    {
        CurrentGameUI()->RemoveCustomStatic("not_enough_money_mine");
        CurrentGameUI()->RemoveCustomStatic("not_enough_money_other");
    }

    //только если находимся в режиме single
    CGameUI* gameUi = CurrentGameUI();
    if (!gameUi)
        return;

    if (gameUi->TalkMenu->IsShown())
    {
        gameUi->TalkMenu->NeedUpdateQuestions();
    }
}

bool CUIActorMenu::ToActorTrade(CUICellItem* itm, bool b_use_cursor_pos)
{
    PIItem iitem = itm->item();
    if (!CanMoveToPartner(iitem))
    {
        return false;
    }

    //	if(m_pActorInvOwner->inventory().CanPutInRuck(iitem))
    {
        CUIDragDropListEx* old_owner = itm->OwnerList();
        CUIDragDropListEx* new_owner = nullptr;
        EDDListType old_owner_type = GetListType(old_owner);
        if (old_owner_type == iQuickSlot)
            return false;

        if (b_use_cursor_pos)
        {
            new_owner = CUIDragDropListEx::m_drag_item->BackList();
            VERIFY(new_owner == m_pLists[eTradeActorList]);
        }
        else
            new_owner = m_pLists[eTradeActorList];

        [[maybe_unused]] bool result = (old_owner_type != iActorBag) ? m_pActorInvOwner->inventory().Ruck(iitem) : true;
        VERIFY(result);
        CUICellItem* i = old_owner->RemoveItem(itm, (old_owner == new_owner));

        if (b_use_cursor_pos)
            new_owner->SetItem(i, old_owner->GetDragItemPosition());
        else
            new_owner->SetItem(i);

        if (old_owner_type != iActorBag)
        {
            SendEvent_Item2Ruck(iitem, m_pActorInvOwner->object_id());
        }
        return true;
    }
}

bool CUIActorMenu::ToPartnerTrade(CUICellItem* itm, bool b_use_cursor_pos)
{
    PIItem iitem = itm->item();
    SInvItemPlace pl;
    pl.type = eItemPlaceRuck;
    if (!m_pPartnerInvOwner->AllowItemToTrade(iitem, pl))
    {
        /// R_ASSERT2( 0, make_string( "Partner can`t cell item (%s)", iitem->NameItem() ) );
        Msg("! Partner can`t cell item (%s)", iitem->NameItem());
        return false;
    }

    CUIDragDropListEx* old_owner = itm->OwnerList();
    CUIDragDropListEx* new_owner = nullptr;

    if (b_use_cursor_pos)
    {
        new_owner = CUIDragDropListEx::m_drag_item->BackList();
        VERIFY(new_owner == m_pLists[eTradePartnerList]);
    }
    else
        new_owner = m_pLists[eTradePartnerList];

    CUICellItem* i = old_owner->RemoveItem(itm, (old_owner == new_owner));

    if (b_use_cursor_pos)
        new_owner->SetItem(i, old_owner->GetDragItemPosition());
    else
        new_owner->SetItem(i);

    UpdatePrices();
    return true;
}

bool CUIActorMenu::ToPartnerTradeBag(CUICellItem* itm, bool b_use_cursor_pos)
{
    CUIDragDropListEx* old_owner = itm->OwnerList();
    CUIDragDropListEx* new_owner = nullptr;

    if (b_use_cursor_pos)
    {
        new_owner = CUIDragDropListEx::m_drag_item->BackList();
        VERIFY(new_owner == m_pLists[eTradePartnerBagList]);
    }
    else
        new_owner = m_pLists[eTradePartnerBagList];

    CUICellItem* i = old_owner->RemoveItem(itm, (old_owner == new_owner));

    if (b_use_cursor_pos)
        new_owner->SetItem(i, old_owner->GetDragItemPosition());
    else
        new_owner->SetItem(i);

    return true;
}

float CUIActorMenu::CalcItemsWeight(CUIDragDropListEx* pList)
{
    float res = 0.0f;

    for (u32 i = 0; i < pList->ItemsCount(); ++i)
    {
        CUICellItem* itm = pList->GetItemIdx(i);
        PIItem iitem = itm->item();
        res += iitem->Weight();
        for (u32 j = 0; j < itm->ChildsCount(); ++j)
        {
            PIItem jitem = itm->Child(j)->item();
            res += jitem->Weight();
        }
    }
    return res;
}

u32 CUIActorMenu::TradePriceOf(CUICellItem& cell, pcstr& refusal)
{
    const std::shared_ptr<TradeSession> trade = m_trade;
    if (!trade)
        return u32(-1);
    const auto price = [&](CUICellItem& c) {
        CInventoryItem& item = *c.item();
        return trade->price(item, item.m_pInventory && item.m_pInventory->GetOwner() == m_pActorInvOwner);
    };
    CInventoryItem& item = *cell.item();
    refusal = trade->refusal(item);
    if (refusal)
        return u32(-1);

    u32 sum = price(cell);
    if (smart_cast<CWeaponAmmo*>(&item))
    {
        for (u32 i = 0; i < cell.ChildsCount(); ++i)
            sum += price(*cell.Child(i));
    }
    return sum;
}

u32 CUIActorMenu::CalcItemsPrice(CUIDragDropListEx* pList, TradeSession& trade, bool bBuying)
{
    u32 res = 0;
    for (u32 i = 0; i < pList->ItemsCount(); ++i)
    {
        CUICellItem* itm = pList->GetItemIdx(i);
        PIItem iitem = itm->item();
        res += trade.price(*iitem, bBuying);
        for (u32 j = 0; j < itm->ChildsCount(); ++j)
        {
            PIItem jitem = itm->Child(j)->item();
            res += trade.price(*jitem, bBuying);
        }
    }

    return res;
}

bool CUIActorMenu::CanMoveToPartner(PIItem pItem)
{
    const TradeTerms& terms = m_pPartnerInvOwner->trade_terms();
    if (!pItem->CanTrade() || !terms.find(true, pItem->object().cNameSect()) || pItem->GetCondition() < terms.least_condition)
        return false;

    float r1 = CalcItemsWeight(m_pLists[eTradeActorList]); // actor
    float r2 = CalcItemsWeight(m_pLists[eTradePartnerList]); // partner
    float itmWeight = pItem->Weight();
    float partner_inv_weight = m_pPartnerInvOwner->inventory().TotalWeight();
    float partner_max_weight = m_pPartnerInvOwner->MaxCarryWeight();

    if (partner_inv_weight - r2 + r1 + itmWeight > partner_max_weight)
    {
        return false;
    }

    luabind::functor<bool> can_move_to_partner;
    if (GEnv.ScriptEngine->functor("actor_menu_inventory.CUIActorMenu_CanMoveToPartner", can_move_to_partner) &&
        !can_move_to_partner(m_pPartnerInvOwner->cast_game_object()->lua_game_object(),
            pItem->object().lua_game_object(), r1, r2, itmWeight, partner_inv_weight, partner_max_weight))
        return false;

    return true;
}

void CUIActorMenu::UpdateActor()
{
    string64 buf;
    xr_sprintf(buf, "%d %s", m_pActorInvOwner->get_money(), StringTable().GetCurrency().c_str());
    m_ActorMoney->SetText(buf);
    if (m_ActorMoney != m_TradeActorMoney)
        m_TradeActorMoney->SetText(buf);

    m_ActorWeightBar->UpdateData(m_pActorInvOwner);
}

void CUIActorMenu::UpdatePartnerBag()
{
    CBaseMonster* monster = smart_cast<CBaseMonster*>(m_pPartnerInvOwner);
    if (monster)
    {
        m_PartnerMoney->SetText("");
    }
    else
    {
        string64 buf;
        if (m_pPartnerInvOwner->Character().endless_money)
            xr_sprintf(buf, "--- %s", StringTable().GetCurrency().c_str());
        else
            xr_sprintf(buf, "%d %s", m_pPartnerInvOwner->get_money(), StringTable().GetCurrency().c_str());
        m_PartnerMoney->SetText(buf);
    }

    const float total = CalcItemsWeight(m_pLists[eTradePartnerBagList]);
    m_PartnerWeightBar->UpdateData(total);
}

void CUIActorMenu::UpdatePrices()
{
    UpdateActor();
    UpdatePartnerBag();
    const std::shared_ptr<TradeSession> trade = m_trade;
    if (!trade)
        return;
    trade->ask_again();

    const u32 actor_price = CalcItemsPrice(m_pLists[eTradeActorList], *trade, true);
    const u32 partner_price = CalcItemsPrice(m_pLists[eTradePartnerList], *trade, false);

    const float actor_weight = CalcItemsWeight(m_pLists[eTradeActorList]);
    const float partner_weight = CalcItemsWeight(m_pLists[eTradePartnerList]);

    m_ActorTradeBar->UpdateData(actor_price, actor_weight);
    m_PartnerTradeBar->UpdateData(partner_price, partner_weight);
}

void CUIActorMenu::OnBtnPerformTrade(CUIWindow* w, void* d)
{
    const std::shared_ptr<TradeSession> trade = m_trade;
    if (!trade || m_pLists[eTradePartnerList]->ItemsCount() == 0)
        return;

    const u32 actor_price = CalcItemsPrice(m_pLists[eTradeActorList], *trade, true);
    const u32 partner_price = CalcItemsPrice(m_pLists[eTradePartnerList], *trade, false);
    if (actor_price >= partner_price)
    {
        TransferItems(m_pLists[eTradeActorList], m_pLists[eTradePartnerBagList], *trade, true, true);
        TransferItems(m_pLists[eTradePartnerList], m_pLists[eTradeActorBagList], *trade, false, true);
    }
    else
        ShowMessage("trade_dont_make", "trade_dont_make", 2.0f);

    SetCurrentItem(nullptr);
    UpdateItemsPlace();
}

void CUIActorMenu::OnBtnPerformTradeBuy(CUIWindow* w, void* d)
{
    const std::shared_ptr<TradeSession> trade = m_trade;
    if (!trade || m_pLists[eTradePartnerList]->ItemsCount() == 0)
    {
        return;
    }

    const u32 price = CalcItemsPrice(m_pLists[eTradePartnerList], *trade, false);
    if (m_pActorInvOwner->get_money() >= price)
    {
        trade->announce(price, 0);
        TransferItems(m_pLists[eTradePartnerList], m_pLists[eTradeActorBagList], *trade, false);
    }
    else
        ShowMessage("not_enough_money_actor", "not_enough_money_mine", 2.0f);
    SetCurrentItem(nullptr);

    UpdateItemsPlace();
}
void CUIActorMenu::OnBtnPerformTradeSell(CUIWindow* w, void* d)
{
    const std::shared_ptr<TradeSession> trade = m_trade;
    if (!trade || m_pLists[eTradeActorList]->ItemsCount() == 0)
    {
        return;
    }

    // The balance of one whose money has no end is a flat number: it says nothing of what he can pay.
    const u32 price = CalcItemsPrice(m_pLists[eTradeActorList], *trade, true);
    if (m_pPartnerInvOwner->get_money() >= price || m_pPartnerInvOwner->Character().endless_money)
    {
        trade->announce(0, price);
        TransferItems(m_pLists[eTradeActorList], m_pLists[eTradePartnerBagList], *trade, true);
    }
    else
        ShowMessage("not_enough_money_partner", "not_enough_money_other", 2.0f);

    SetCurrentItem(nullptr);

    UpdateItemsPlace();
}

void CUIActorMenu::TransferItems(
    CUIDragDropListEx* pSellList, CUIDragDropListEx* pBuyList, TradeSession& trade, bool bBuying, bool bFree)
{
    while (pSellList->ItemsCount())
    {
        CUICellItem* cell_item = pSellList->RemoveItem(pSellList->GetItemIdx(0), false);
        PIItem item = cell_item->item();
        trade.transfer(*item, bBuying, bFree);

        if (bBuying)
        {
            SInvItemPlace pl;
            pl.type = eItemPlaceRuck;
            if (trade.trader().CInventoryOwner::AllowItemToTrade(item, pl))
            {
                pBuyList->SetItem(cell_item);
            }
        }
        else
        {
            pBuyList->SetItem(cell_item);
        }
    }
    if (!bFree)
    {
        trade.close_deal();
    }
}

//Alundaio: Donate current item while in trade menu
void CUIActorMenu::DonateCurrentItem(CUICellItem* cell_item)
{
    if (!m_trade || !m_pLists[eTradePartnerList])
        return;

    CUIDragDropListEx* invlist = GetListByType(iActorBag);
    if (!invlist->IsOwner(cell_item))
        return;

    PIItem item = cell_item->item();
    if (!item)
        return;

    CUICellItem* itm = invlist->RemoveItem(cell_item, false);

    std::shared_ptr(m_trade)->transfer(*item, true, true);

    m_pLists[eTradePartnerList]->SetItem(itm);

    SetCurrentItem(nullptr);
    UpdateItemsPlace();
}
//-Alundaio
