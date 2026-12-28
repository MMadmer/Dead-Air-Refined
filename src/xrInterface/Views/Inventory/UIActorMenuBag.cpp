// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Inventory/UIActorMenuBag.h"

#include "xrInterface/Model/Workshop.h"
#include "xrInterface/Views/Inventory/UIActorMenu.h"
#include "xrInterface/Views/Items/UICharacterInfo.h"
#include "xrInterface/Views/Items/UIDragDropListEx.h"
#include "xrInterface/Views/Items/UIWeightBar.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/XML/xrUIXmlParser.h"

CActorMenuBag::CActorMenuBag(CUIActorMenu& menu, CUIXml& xml) : m_menu(menu)
{
    m_face = xr_new<CUICharacterInfo>();
    m_face->SetAutoDelete(true);
    menu.AttachChild(m_face);
    m_face->InitCharacterInfo(&xml, "actor_ch_info");

    m_load = xr_new<CUIWeightBar>();
    m_load->SetAutoDelete(true);
    menu.AttachChild(m_load);
    m_load->init_from_xml(xml, "actor");
    m_load->SetHintWnd(menu.get_hint_wnd());

    m_money = UIHelper::CreateStatic(xml, "actor_money_static", &menu, false);
    if (menu.m_bench_frame)
    {
        m_bench_load = xr_new<CUIWeightBar>();
        m_bench_load->SetAutoDelete(true);
        menu.AttachChild(m_bench_load);
        m_bench_load->init_from_xml(xml, "workshop:actor");
        m_bench_load->SetHintWnd(menu.get_hint_wnd());
        m_bench_money = UIHelper::CreateStatic(xml, "workshop:actor_money_static", &menu, false);
    }
    m_clock = UIHelper::CreateStatic(xml, "clock_value", &menu, false);

    menu.CreateList(xml, CUIActorMenu::eInventoryBagList, "dragdrop_bag", true);
}

void CActorMenuBag::Bind(ui::Binder& shown)
{
    const ui::Inventory& inventory = ui::inventory();
    shown.Bind(inventory.actor,
        [this](const ui::PersonView& actor)
        {
            if (actor.id == ui::PersonView::Nobody)
                m_face->ClearInfo();
            else
                m_face->InitCharacter(actor.id);
        });
    for (CUIWeightBar* const bar : {m_load, m_bench_load})
    {
        if (bar)
            shown.Bind(inventory.load, [bar](const ui::LoadView& load) { bar->Show(load); });
    }
    for (CUIStatic* const sum : {m_money, m_bench_money})
    {
        if (sum)
            shown.Bind(inventory.money, [sum](u32 money) { sum->SetText(ui::sum_words(money).c_str()); });
    }
    if (m_clock)
        shown.Bind(inventory.clock, [this](const shared_str& clock) { m_clock->SetText(clock.c_str()); });
    shown.Watch(inventory.bag, [this] { m_menu.ShowPane(EInventoryPane::Actor); });
}

void CActorMenuBag::ShowFor(EMenuMode mode)
{
    CUIActorMenu::ShowIfExist(m_menu.m_pLists[CUIActorMenu::eInventoryBagList], mode != mmTrade);
    CUIActorMenu::ShowIfExist(m_clock, mode == mmInventory);
    const bool bench = m_menu.AtBench();
    static_cast<CUIWindow*>(m_load)->Show(!bench);
    CUIActorMenu::ShowIfExist(m_bench_load, bench);
    // the purse of the bench has no room for the face
    const bool purse = bench && m_bench_money;
    CUIActorMenu::ShowIfExist(m_bench_money, purse);
    CUIActorMenu::ShowIfExist(m_money, !purse);
    m_face->Show(!purse);
}
