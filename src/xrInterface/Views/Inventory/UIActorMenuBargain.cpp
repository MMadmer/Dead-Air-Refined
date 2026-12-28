// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Inventory/UIActorMenuBargain.h"

#include "xrInterface/Model/Workshop.h"
#include "xrInterface/Views/Inventory/UIActorMenu.h"
#include "xrInterface/Views/Items/UIDragDropListEx.h"
#include "xrInterface/Views/Items/UITradeBar.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrUICore/Buttons/UI3tButton.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
// The last of a button's keys; a layout gives the first ones.
constexpr size_t PadKey = 3;

void set_pad_key(CUI3tButton* button, bool has)
{
    if (!button)
        return;
    button->SetAccelerator(has ? kUI_ACTION_2 : -1, false, PadKey);
    button->Stale();
}
} // namespace

CActorMenuBargain::CActorMenuBargain(CUIActorMenu& menu, CUIXml& xml) : m_menu(menu)
{
    m_barter = UIHelper::Create3tButton(xml, "trade_barter_button", &menu, false);
    m_buy = UIHelper::Create3tButton(xml, "trade_buy_button", &menu, false);
    m_sell = UIHelper::Create3tButton(xml, "trade_sell_button", &menu, false);
    menu.RegisterCallback(m_barter, BUTTON_CLICKED, MakeDelegate<&CActorMenuBargain::OnBarter>(this));
    menu.RegisterCallback(m_buy, BUTTON_CLICKED, MakeDelegate<&CActorMenuBargain::OnBuy>(this));
    menu.RegisterCallback(m_sell, BUTTON_CLICKED, MakeDelegate<&CActorMenuBargain::OnSell>(this));

    const auto bar = [&](pcstr node)
    {
        auto* const made = xr_new<CUITradeBar>();
        made->SetAutoDelete(true);
        made->init_from_xml(xml, node);
        menu.AttachChild(made);
        return made;
    };
    m_actor_bar = bar("right_delimiter");
    m_partner_bar = bar("left_delimiter");
    m_partner_money = UIHelper::CreateStatic(xml, "partner_money_static", &menu, false);

    menu.CreateList(xml, CUIActorMenu::eTradeActorList, "dragdrop_actor_trade", true);
    menu.CreateList(xml, CUIActorMenu::eTradeActorBagList, "dragdrop_actor_trade_bag", true);
    menu.CreateList(xml, CUIActorMenu::eTradePartnerList, "dragdrop_partner_trade", true);
    menu.CreateList(xml, CUIActorMenu::eTradePartnerBagList, "dragdrop_partner_bag", true);
}

void CActorMenuBargain::Bind(ui::Binder& shown)
{
    const ui::Inventory& inventory = ui::inventory();
    const auto table = [&](const ui::List<ui::ItemView>& things, CUIActorMenu::eActorMenuListType id)
    {
        shown.Watch(things,
            [this, &things, id]
            {
                if (CUIDragDropListEx* const list = m_menu.m_pLists[id]; list && m_menu.GetMenuMode() == mmTrade)
                    list->Show(things);
                ShowDeal();
            });
    };
    table(inventory.sells, CUIActorMenu::eTradeActorList);
    table(inventory.buys, CUIActorMenu::eTradePartnerList);
    shown.Bind(inventory.sell, [this](const ui::DealView&) { ShowDeal(); });
    shown.Bind(inventory.buy, [this](const ui::DealView&) { ShowDeal(); });
    shown.Bind(inventory.barter, [this](bool) { ShowKind(); });
    shown.Bind(inventory.partner_money, [this](const std::optional<u32>&) { ShowKind(); });
}

void CActorMenuBargain::ShowDeal()
{
    const ui::Inventory& inventory = ui::inventory();
    const ui::DealView& sell = inventory.sell;
    const ui::DealView& buy = inventory.buy;
    m_actor_bar->Show(sell);
    m_partner_bar->Show(buy);

    const bool trade = m_menu.GetMenuMode() == mmTrade;
    if (m_barter)
        m_barter->Enable(trade && inventory.barter && !inventory.buys.Empty() && buy.affordable);
    if (m_buy)
        m_buy->Enable(trade && !inventory.barter && !inventory.buys.Empty() && buy.affordable);
    if (m_sell)
        m_sell->Enable(trade && !inventory.barter && !inventory.sells.Empty() && sell.affordable);
}

void CActorMenuBargain::ShowKind()
{
    const ui::Inventory& inventory = ui::inventory();
    const bool trade = m_menu.GetMenuMode() == mmTrade;
    const bool barter = inventory.barter;
    CUIActorMenu::ShowIfExist(m_barter, trade && barter);
    CUIActorMenu::ShowIfExist(m_buy, trade && !barter);
    CUIActorMenu::ShowIfExist(m_sell, trade && !barter);
    // Show enables a button too.
    ShowDeal();

    if (!m_partner_money)
        return;
    const std::optional<u32>& money = inventory.partner_money;
    m_partner_money->Show(trade && !barter && money);
    if (money)
        m_partner_money->SetText(ui::sum_words(*money).c_str());
}

void CActorMenuBargain::ShowFor(EMenuMode mode)
{
    const bool trade = mode == mmTrade;
    using Menu = CUIActorMenu;
    for (const auto id : {Menu::eTradeActorList, Menu::eTradeActorBagList, Menu::eTradePartnerList,
             Menu::eTradePartnerBagList})
        Menu::ShowIfExist(m_menu.m_pLists[id], trade);
    static_cast<CUIWindow*>(m_actor_bar)->Show(trade);
    static_cast<CUIWindow*>(m_partner_bar)->Show(trade);
    ShowKind();
}

void CActorMenuBargain::SetSide(bool partners)
{
    const bool trade = m_menu.GetMenuMode() == mmTrade;
    set_pad_key(m_barter, trade);
    set_pad_key(m_buy, trade && partners);
    set_pad_key(m_sell, trade && !partners);
}

void CActorMenuBargain::Deal(int way)
{
    const pcstr refusal = ui::inventory().trade(way);
    m_menu.SetCurrentItem(nullptr);
    m_menu.Refused(refusal);
}

void CActorMenuBargain::DealAll(bool buy_first)
{
    const ui::Inventory& inventory = ui::inventory();
    const bool buys = !inventory.buys.Empty(), sells = !inventory.sells.Empty();
    if (inventory.barter)
        Deal(0);
    else if (buys && (!sells || buy_first))
        Deal(1);
    else if (sells)
        Deal(-1);
}
