// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Inventory/UIActorMenuSearch.h"

#include "xrInterface/Views/Inventory/UIActorMenu.h"
#include "xrInterface/Views/Items/UICharacterInfo.h"
#include "xrInterface/Views/Items/UIDragDropListEx.h"
#include "xrInterface/Views/Items/UIItemPicture.h"
#include "xrInterface/Views/Items/UIWeightBar.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrInterface/Views/Pda/UIPdaPage.h"
#include "xrUICore/Buttons/UI3tButton.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/XML/xrUIXmlParser.h"

CActorMenuSearch::CActorMenuSearch(CUIActorMenu& menu, CUIXml& xml) : m_menu(menu)
{
    m_face = xr_new<CUICharacterInfo>();
    m_face->SetAutoDelete(true);
    menu.AttachChild(m_face);
    m_face->InitCharacterInfo(&xml, "partner_ch_info");
    m_attitude = pda::make_shape(xml, "partner_ch_info:attitude_sign", m_face);
    if (m_attitude)
        m_attitude_gap = m_attitude->GetWndPos().x;
    if (const CUIStatic* const name = m_face->GetIcon(CUICharacterInfo::eName))
    {
        m_name_at = name->GetWndPos().y;
        m_name_alone_at = xml.ReadAttribFlt("partner_ch_info:name_static", 0, "alone_y", m_name_at);
    }

    m_box_name = UIHelper::CreateStatic(xml, "box_name", &menu, false);
    if (xml.NavigateToNode("box_picture", 0))
    {
        m_box_look = xr_new<CUIItemIcon>("Box");
        m_box_look->SetAutoDelete(true);
        menu.AttachChild(m_box_look);
        CUIXmlInit::InitStatic(xml, "box_picture", 0, m_box_look);
    }

    m_take_all = UIHelper::Create3tButton(xml, "takeall_button", &menu);
    menu.RegisterCallback(m_take_all, BUTTON_CLICKED, MakeDelegate<&CUIActorMenu::OnBtnTakeAll>(&menu));

    m_load_on_button = m_take_all && xml.NavigateToNode("takeall_button:partner_weight", 0);
    m_load = xr_new<CUIWeightBar>();
    m_load->SetAutoDelete(true);
    m_load->init_from_xml(xml, m_load_on_button ? "takeall_button:partner" : "partner");
    if (m_load_on_button)
        m_take_all->AttachChild(m_load);
    else
        menu.AttachChild(m_load);

    menu.CreateList(xml, CUIActorMenu::eSearchLootBagList, "dragdrop_deadbody_bag", true);
}

void CActorMenuSearch::Bind(ui::Binder& shown)
{
    const ui::Inventory& inventory = ui::inventory();
    shown.Bind(inventory.partner, [this](const ui::PersonView&) { ShowWho(); });
    shown.Bind(inventory.box, [this](const shared_str&) { ShowWho(); });
    shown.Bind(inventory.box_look, [this](const ui::ItemView&) { ShowWho(); });
    shown.Bind(inventory.partner_money, [this](const std::optional<u32>&) { PlaceName(); });
    shown.Bind(inventory.their_load, [this](const ui::LoadView& load) { m_load->Show(load); });
    shown.Watch(inventory.theirs, [this] { ShowTheirs(); });
}

void CActorMenuSearch::ShowWho()
{
    const ui::Inventory& inventory = ui::inventory();
    const EMenuMode mode = m_menu.GetMenuMode();
    // the bench tells about its technician itself
    const bool other_side = mode == mmTrade || mode == mmDeadBodySearch || (mode == mmUpgrade && !m_menu.AtBench());
    const u16 id = inventory.partner->id;
    const bool person = other_side && id != ui::PersonView::Nobody;
    m_face->Show(person);
    if (person)
        m_face->InitCharacter(id);
    PlaceName();

    const bool box = mode == mmDeadBodySearch && !person;
    if (m_box_name)
    {
        m_box_name->Show(box);
        m_box_name->SetText(inventory.box->c_str());
    }
    if (m_box_look)
    {
        m_box_look->Show(inventory.box_look);
        m_box_look->SetVisible(box);
    }
}

void CActorMenuSearch::PlaceName()
{
    CUIStatic* const name = m_face->GetIcon(CUICharacterInfo::eName);
    if (!name || !m_face->IsShown())
        return;
    const ui::PersonView& person = m_face->Person();
    const std::optional<u32>& money = ui::inventory().partner_money;
    const Fvector2 at{name->GetWndPos().x, person.faction_sign.size() || money ? m_name_at : m_name_alone_at};
    name->SetWndPos(at);
    if (!m_attitude)
        return;

    pda::set_attitude(m_attitude, person.attitude);
    CUILines& words = *name->TextItemControl();
    words.m_wndSize = name->GetWndSize();
    words.ParseText(true);
    m_attitude->SetWndPos({at.x + words.GetTextOffset().x + words.GetVisibleWidth() + m_attitude_gap,
        at.y + (name->GetHeight() - m_attitude->GetHeight()) * 0.5f});
}

void CActorMenuSearch::ShowTheirs()
{
    m_menu.ShowPane(m_menu.GetMenuMode() == mmTrade ? EInventoryPane::Trader : EInventoryPane::Loot);
    if (m_take_all)
        m_take_all->Enable(m_menu.GetMenuMode() == mmDeadBodySearch && !ui::inventory().theirs.Empty());
}

void CActorMenuSearch::ShowFor(EMenuMode mode)
{
    const bool search = mode == mmDeadBodySearch;
    CUIActorMenu::ShowIfExist(m_menu.m_pLists[CUIActorMenu::eSearchLootBagList], search);
    CUIActorMenu::ShowIfExist(m_take_all, search);
    static_cast<CUIWindow*>(m_load)->Show(m_load_on_button || search || mode == mmTrade);
    ShowWho();
}

void CActorMenuSearch::SetSide(bool theirs)
{
    if (!m_take_all)
        return;
    constexpr size_t pad_key = 3; // of a button's four the last one; a layout gives the first ones
    m_take_all->SetAccelerator(theirs && m_menu.GetMenuMode() == mmDeadBodySearch ? kUI_ACTION_2 : -1, false, pad_key);
    m_take_all->Stale();
}
