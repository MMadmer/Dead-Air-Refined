#include "pch_script.h"
#include "interface/ui/UIActorMenu.h"
#include "interface/ui/UIInventoryUpgradeWnd.h"
#include "interface/ui/UIInvUpgradeInfo.h"
#include "interface/ui/UIDragDropListEx.h"
#include "interface/ui/UIDragDropReferenceList.h"
#include "interface/ui/UICharacterInfo.h"
#include "item/inventory_item.h"
#include "interface/ui/UICellItem.h"
#include "item/InventoryOwner.h"
#include "interface/GameUI.h"
#include "xrUICore/Buttons/UI3tButton.h"
#include "interface/ui/UITalkWnd.h"
#include "base/inventory_space.h"
#include "xrUICore/Buttons/UIButton.h"
#include "xrUICore/ui_defs.h"
#include "xrUICore/Windows/UIWindow.h"

void CUIActorMenu::InitUpgradeMode()
{
    ShowIfExist(GetModeSpecificPartnerInfo(mmUpgrade), true);
    m_PartnerMoney->Show(false);
    ShowIfExist(m_pUpgradeWnd, true);
    ShowIfExist(m_pQuickSlot, true);
    m_pLists[eInventoryBagList]->Show(true);

    InitInventoryContents(m_pLists[eInventoryBagList]);
    VERIFY(m_pPartnerInvOwner);
    m_pPartnerInvOwner->StartTrading();
}

void CUIActorMenu::DeInitUpgradeMode()
{
    ShowIfExist(GetModeSpecificPartnerInfo(mmUpgrade), false);
    if (m_pUpgradeWnd)
    {
        m_pUpgradeWnd->Show(false);
        m_pUpgradeWnd->set_info_cur_upgrade(nullptr);
        m_pUpgradeWnd->m_btn_repair->Enable(false);
    }

    if (m_upgrade_selected)
    {
        m_upgrade_selected->Mark(false);
        m_upgrade_selected = nullptr;
    }
    if (m_pPartnerInvOwner)
    {
        m_pPartnerInvOwner->StopTrading();
    }

    if (!CurrentGameUI())
        return;
    //только если находимся в режиме single
    CGameUI* gameUi = CurrentGameUI();
    if (!gameUi)
        return;

    if (gameUi->TalkMenu->IsShown())
    {
        gameUi->TalkMenu->NeedUpdateQuestions();
    }
}

void CUIActorMenu::SetupUpgradeItem()
{
    if (m_upgrade_selected)
    {
        m_upgrade_selected->Mark(false);
    }

    bool can_upgrade = false;
    PIItem item = CurrentIItem();
    if (item)
    {
        m_upgrade_selected = CurrentItem();
        m_upgrade_selected->Mark(true);
        can_upgrade = CanUpgradeItem(item);
    }

    // No window when its layout would not load: DAR2's 4:3 inventory_upgrade.xml misses an end
    // tag, and the mechanic's menu used to crash on opening there.
    if (m_pUpgradeWnd)
        m_pUpgradeWnd->InitInventory(CurrentItem(), can_upgrade);
    if (m_upgrade_info)
    {
        m_upgrade_info->Show(false);
    }

    UpdateUpgradeItem();
}

void CUIActorMenu::UpdateUpgradeItem()
{
}

void CUIActorMenu::TrySetCurUpgrade()
{
    if (!m_upgrade_info || !m_pUpgradeWnd)
        return;
    Upgrade_type* upgr = m_upgrade_info->get_upgrade();
    if (!upgr)
        return;
    m_pUpgradeWnd->DBClickOnUIUpgrade(upgr);
}

bool CUIActorMenu::SetInfoCurUpgrade(Upgrade_type* upgrade_type, CInventoryItem* inv_item)
{
    if (!m_upgrade_info)
        return false;
    bool res = m_upgrade_info->init_upgrade(upgrade_type, inv_item);

    if (!upgrade_type)
    {
        return false;
    }

    fit_in_rect(m_upgrade_info, Frect().set(0.0f, 0.0f, UI_BASE_WIDTH, UI_BASE_HEIGHT), 0.0f, GetWndRect().lt.x);
    return res;
}

PIItem CUIActorMenu::get_upgrade_item() { return (m_upgrade_selected) ? m_upgrade_selected->item() : nullptr; }
void CUIActorMenu::SeparateUpgradeItem()
{
    VERIFY(m_upgrade_selected);
    if (!m_upgrade_selected || !m_upgrade_selected->item())
    {
        return;
    }
    CUIDragDropListEx* list_owner = m_upgrade_selected->OwnerList();
    if (list_owner && (GetListType(list_owner) != iActorBag))
    {
        return;
    }

    m_upgrade_selected->Mark(false);
    CUICellItem* ci = list_owner->RemoveItem(m_upgrade_selected, false);
    list_owner->SetItem(ci);
}
