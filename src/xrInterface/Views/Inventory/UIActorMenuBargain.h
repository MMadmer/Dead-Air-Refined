// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Model/Inventory.h"

class CUI3tButton;
class CUIActorMenu;
class CUIStatic;
class CUITradeBar;
class CUIWindow;
class CUIXml;

// The trade of CUIActorMenu: the tables, the sums and the weights of both sides, the deal itself, what the trader is
// good for. One who barters gives things for things and has one button for both tables.
class CActorMenuBargain
{
    CUIActorMenu& m_menu;
    // Drawn over the buttons: a layout may put the numbers on them.
    CUI3tButton *m_barter, *m_buy, *m_sell;
    CUITradeBar *m_actor_bar, *m_partner_bar;
    CUIStatic* m_partner_money;

    void ShowDeal();
    void ShowKind();
    void Deal(int way);

public:
    CActorMenuBargain(CUIActorMenu& menu, CUIXml& xml);

    void Bind(ui::Binder& shown);
    void ShowFor(EMenuMode mode);
    // Whose button the gamepad's one presses: the sign stands on it.
    void SetSide(bool partners);

    // Both tables, by the keyboard: one side of the deal and then the other.
    void DealAll(bool buy_first);

    void OnBarter(CUIWindow*, void*) { Deal(0); }
    void OnBuy(CUIWindow*, void*) { Deal(1); }
    void OnSell(CUIWindow*, void*) { Deal(-1); }
};
