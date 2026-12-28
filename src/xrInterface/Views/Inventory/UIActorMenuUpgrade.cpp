// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The window of things at the bench of a technician: a thing is chosen in the bag and lies on the bench until another
// is.

#include "pch.hpp"
#include "xrInterface/Views/Inventory/UIActorMenu.h"

#include "xrInterface/Views/Inventory/UIInventoryUpgradeWnd.h"
#include "xrInterface/Views/Items/UIDragDropListEx.h"

void CUIActorMenu::InitUpgradeMode()
{
    ui::workshop().open(m_partner);
    ShowIfExist(m_pUpgradeWnd, true);
    SetPadHint(kUI_TAB_PREV, "st_workshop_thing");
}

void CUIActorMenu::DeInitUpgradeMode()
{
    ShowIfExist(m_pUpgradeWnd, false);
    SetPadHint(kUI_TAB_PREV, nullptr);
    if (CUICellItem* const cell = m_upgrade_selected)
        cell->Mark(false);
    m_upgrade_selected = nullptr;
    ui::workshop().close();
}

void CUIActorMenu::SetupUpgradeItem()
{
    if (const u16 id = CurrentId(); id != ui::ItemView::NoObject)
        ui::workshop().lay(id);
    UpdateUpgradeItem();
}

// The cell of the thing on the bench is marked, whichever holds it now.
void CUIActorMenu::UpdateUpgradeItem()
{
    const u16 id = get_upgrade_item();
    CUICellItem* const cell = id != ui::ItemView::NoObject ? CellOfItem(id) : nullptr;
    CUICellItem* const marked = m_upgrade_selected;
    if (cell == marked)
        return;
    if (marked)
        marked->Mark(false);
    if (cell)
        cell->Mark(true);
    m_upgrade_selected = cell;
}

// The next thing of the bag the technician can do something with.
void CUIActorMenu::StepUpgradeItem(int way)
{
    CUIDragDropListEx* const bag = m_pLists[eInventoryBagList];
    const int count = bag ? int(bag->ItemsCount()) : 0;
    int now = -1;
    for (int i = 0; i < count && now < 0; ++i)
    {
        if (bag->GetItemIdx(u32(i)) == static_cast<CUICellItem*>(m_upgrade_selected))
            now = i;
    }
    if (now < 0 && way < 0)
        now = 0;
    for (int step = 1; step <= count; ++step)
    {
        CUICellItem* const cell = bag->GetItemIdx(u32((now + way * step + count) % count));
        if (cell->m_filtered_out || !ui::workshop().fits(cell->view().id))
            continue;
        SetCurrentItem(cell);
        SetupUpgradeItem();
        return;
    }
}

void CUIActorMenu::TrySetCurUpgrade()
{
    if (m_pUpgradeWnd)
        m_pUpgradeWnd->Install();
}

void CUIActorMenu::TryRepairItem(CUIWindow*, void*) { ui::workshop().repair(); }

u16 CUIActorMenu::get_upgrade_item() const { return ui::workshop().bench->item.id; }
