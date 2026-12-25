////////////////////////////////////////////////////////////////////////////
//	Module 		: UIActorMenu_action.cpp
//	Created 	: 14.10.2008
//	Author		: Evgeniy Sokolov (sea)
//	Description : UI ActorMenu actions implementation
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "interface/ui/UIActorMenu.h"
#include "xrUICore/ComboBox/UIComboBox.h"
#include "item/Inventory.h"
#include "item/inventory_item.h"
#include "Common/object_broker.h"
#include "xrUICore/Cursor/UICursor.h"
#include "interface/ui/UICellItem.h"
#include "interface/ui/UIItemInfo.h"
#include "interface/ui/UIDragDropListEx.h"
#include "interface/ui/UIInventoryUpgradeWnd.h"
#include "xrUICore/Buttons/UI3tButton.h"
#include "xrUICore/Buttons/UIBtnHint.h"
#include "xrUICore/PropertiesBox/UIPropertiesBox.h"
#include "interface/ui/UIActorMenuHotkeys.h"
#include "interface/ui/UIItemCompare.h"
#include "object/GameObject.h"
#include "item/InventoryOwner.h"
#include "object/script_game_object.h"
#include "interface/ui/UIActorMenuTools.h"
#include "interface/ui/UIDialogWnd.h"
#include "xrEngine/ObjectRef.h"
#include "base/character_definitions.h"
#include "base/inventory_space.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/ui_base.h"
#include "xrUICore/UIMessages.h"
#include "xrUICore/Windows/UIWindow.h"

bool CUIActorMenu::AllowItemDrops(EDDListType from, EDDListType to)
{
    xr_vector<EDDListType>& v = m_allowed_drops[to];
    xr_vector<EDDListType>::iterator it = std::find(v.begin(), v.end(), from);

    return (it != v.end());
}
class CUITrashIcon : public ICustomDrawDragItem
{
    CUIStatic m_icon{ "Trash icon" };

public:
    CUITrashIcon()
    {
        m_icon.SetWndSize(Fvector2().set(29.0f * UI().get_current_kx(), 36.0f)); // XXX: unhardcode size
        m_icon.SetStretchTexture(true);
        //		m_icon.SetAlignment		(waCenter);
        m_icon.InitTexture("ui_inGame2_inv_trash"); // XXX: unhardcode texture
    }

    void OnDraw(CUIDragItem* drag_item) override
    {
        Fvector2 pos = drag_item->GetWndPos();
        Fvector2 icon_sz = m_icon.GetWndSize();
        Fvector2 drag_sz = drag_item->GetWndSize();

        pos.x -= icon_sz.x;
        pos.y += drag_sz.y;

        m_icon.SetWndPos(pos);
        m_icon.Draw();
    }
};
void CUIActorMenu::OnDragItemOnTrash(CUIDragItem* item, bool b_receive)
{
    if (b_receive && !CurrentIItem()->IsQuestItem())
        item->SetCustomDraw(xr_new<CUITrashIcon>());
    else
        item->SetCustomDraw(nullptr);
}

bool CUIActorMenu::DropItemOnAnotherItem(EDDListType t_old, EDDListType t_new, CUIDragDropListEx* old_owner, CUIDragDropListEx* new_owner)
{
    //Alundaio: Here we export the action of dragging one inventory item on top of another!
    luabind::functor<bool> funct1;
    if (GEnv.ScriptEngine->functor("actor_menu_inventory.CUIActorMenu_OnItemDropped", funct1))
    {
        //If list only has 1 item, get it, otherwise try to get item at current drag position
        CUICellItem* _citem = new_owner->ItemsCount() == 1 ? new_owner->GetItemIdx(0) : nullptr;
        if (!_citem)
        {
            // The target is the item under the cursor. The stock pick used the dragged icon's
            // top-left corner instead, so a stack landed only when that corner - half a cell or
            // more away from the pointer, a whole cell for the big icons - happened to sit on
            // the other item; players reported merging "from the fourth or fifth try". The
            // corner stays as the fallback for a drop whose pointer is over an empty cell.
            CUICellContainer* c = old_owner->GetContainer();
            const auto pick = [&](const Fvector2& at) -> CUICellItem*
            {
                const Ivector2 c_pos = c->PickCell(at);
                if (!c->ValidCell(c_pos))
                    return nullptr;
                CUICell& ui_cell = c->GetCellAt(c_pos);
                return ui_cell.Empty() ? nullptr : ui_cell.m_item;
            };
            _citem = pick(GetUICursor().GetCursorPosition());
            if (!_citem)
                _citem = pick(old_owner->GetDragItemPosition());
        }

        const PIItem _iitem = _citem ? _citem->item() : nullptr;

        // Callback handles dropping item on item, in other cases (moving, dropping from inventory) we do not fire it.
        if (!_iitem)
            return true;

        CGameObject* GO1 = smart_cast<CGameObject*>(CurrentIItem());
        CGameObject* GO2 = smart_cast<CGameObject*>(_iitem);

        return funct1(GO1 ? GO1->lua_game_object() : nullptr, GO2 ? GO2->lua_game_object() : nullptr, (int)t_old, (int)t_new);
    }

    return true;
}

bool CUIActorMenu::OnItemDrop(CUICellItem* itm)
{
    InfoCurItem(nullptr);
    CUIDragDropListEx* old_owner = itm->OwnerList();
    CUIDragDropListEx* new_owner = CUIDragDropListEx::m_drag_item->BackList();
    if (!old_owner || !new_owner)
    {
        return false;
    }
    EDDListType t_new = GetListType(new_owner);
    EDDListType t_old = GetListType(old_owner);

    if (!AllowItemDrops(t_old, t_new))
    {
        Msg("incorrect action [%d]->[%d]", t_old, t_new);
        return true;
    }

    if (old_owner == new_owner)
    {
        DropItemOnAnotherItem(t_old, t_new, old_owner, new_owner);
        return false;
    }

    switch (t_new)
    {
    case iTrashSlot:
    {
        if (CurrentIItem()->IsQuestItem())
            return true;

        if (t_old == iQuickSlot)
        {
            old_owner->RemoveItem(itm, false);
            return true;
        }
        SendEvent_Item_Drop(CurrentIItem(), m_pActorInvOwner->object_id());
        SetCurrentItem(nullptr);
        break;
    }
    case iActorSlot:
    {
        // if(GetSlotList(CurrentIItem()->GetSlot())==new_owner)
        u16 slot_to_place;
        if (CanSetItemToList(CurrentIItem(), new_owner, slot_to_place))
            ToSlot(itm, true, slot_to_place);
        break;
    }
    case iActorBag:
    {
        ToBag(itm, true);
        break;
    }
    case iActorBelt:
    {
        ToBelt(itm, true);
        break;
    }
    case iActorTrade:
    {
        ToActorTrade(itm, true);
        break;
    }
    case iPartnerTrade:
    {
        if (t_old != iPartnerTradeBag)
            return false;
        ToPartnerTrade(itm, true);
        break;
    }
    case iPartnerTradeBag:
    {
        if (t_old != iPartnerTrade)
            return false;
        ToPartnerTradeBag(itm, true);
        break;
    }
    case iDeadBodyBag:
    {
        ToDeadBodyBag(itm, true);
    break;
    }
    case iQuickSlot:
    {
        ToQuickSlot(itm);
        break;
    }
    default: break;
    };

    OnItemDropped(CurrentIItem(), new_owner, old_owner);

    if (!DropItemOnAnotherItem(t_old, t_new, old_owner, new_owner))
        return false;

    UpdateItemsPlace();

    return true;
}

bool CUIActorMenu::OnItemStartDrag(CUICellItem* itm)
{
    InfoCurItem(nullptr);
    return false; // default behaviour
}

bool CUIActorMenu::OnItemDbClick(CUICellItem* itm)
{
    SetCurrentItem(itm);
    InfoCurItem(nullptr);
    CUIDragDropListEx* old_owner = itm->OwnerList();
    EDDListType t_old = GetListType(old_owner);

    switch (t_old)
    {
    case iActorSlot:
    {
        if (m_currMenuMode == mmDeadBodySearch)
            ToDeadBodyBag(itm, false);
        else
            ToBag(itm, false);
        break;
    }
    case iActorBag:
    {
        if (m_currMenuMode == mmTrade)
        {
            ToActorTrade(itm, false);
            break;
        }
        else if (m_currMenuMode == mmDeadBodySearch)
        {
            ToDeadBodyBag(itm, false);
            break;
        }
        if (m_currMenuMode != mmUpgrade && TryUseItem(itm))
        {
            break;
        }
        if (TryActiveSlot(itm))
        {
            break;
        }
        PIItem iitem_to_place = itm->item();
        if (!m_pActorInvOwner->inventory().SlotIsPersistent(iitem_to_place->BaseSlot())
            && m_pActorInvOwner->inventory().ItemFromSlot(iitem_to_place->BaseSlot()) == iitem_to_place)
        {
            ToBag(itm, false);
        }
        else if (!ToSlot(itm, false, iitem_to_place->BaseSlot()))
        {
            if (!ToBelt(itm, false))
                ToSlot(itm, true, iitem_to_place->BaseSlot());
        }
        break;
    }
    case iActorBelt:
    {
        ToBag(itm, false);
        break;
    }
    case iActorTrade:
    {
        ToBag(itm, false);
        break;
    }
    case iPartnerTradeBag:
    {
        ToPartnerTrade(itm, false);
        break;
    }
    case iPartnerTrade:
    {
        ToPartnerTradeBag(itm, false);
        break;
    }
    case iDeadBodyBag:
    {
        ToBag(itm, false);
        break;
    }
    case iQuickSlot:
    {
        ToQuickSlot(itm);
        break;
    }
    default: break;
    } // switch (t_old)

    UpdateItemsPlace();

    return true;
}

bool CUIActorMenu::OnItemSelected(CUICellItem* itm)
{
    SetCurrentItem(itm);
    InfoCurItem(nullptr);
    m_item_info_view = false;
    return false;
}

bool CUIActorMenu::OnItemRButtonClick(CUICellItem* itm)
{
    SetCurrentItem(itm);
    InfoCurItem(nullptr);
    ActivatePropertiesBox();
    m_item_info_view = false;
    return false;
}

bool CUIActorMenu::OnItemFocusReceive(CUICellItem* itm)
{
    InfoCurItem(nullptr);
    m_item_info_view = true;

    itm->m_selected = true;
    set_highlight_item(itm);
    TryHoverHotkey(itm);

	luabind::functor<bool> funct1;
	if (GEnv.ScriptEngine->functor("actor_menu_inventory.CUIActorMenu_OnItemFocusReceive", funct1))
	{
		PIItem _iitem = itm->item();

        const CGameObject* GO = _iitem ? smart_cast<CGameObject*>(_iitem) : nullptr;
		if (GO)
			funct1(GO->lua_game_object());
	}
    return true;
}

bool CUIActorMenu::OnItemFocusLost(CUICellItem* itm)
{
    if (itm)
    {
        itm->m_selected = false;
    }
    InfoCurItem(nullptr);
    clear_highlight_lists();

	luabind::functor<bool> funct1;
	if (GEnv.ScriptEngine->functor("actor_menu_inventory.CUIActorMenu_OnItemFocusLost", funct1))
	{
		PIItem _iitem = itm->item();

        const CGameObject* GO = _iitem ? smart_cast<CGameObject*>(_iitem) : nullptr;
		if (GO)
			funct1(GO->lua_game_object());
	}

    return true;
}

bool CUIActorMenu::OnItemFocusedUpdate(CUICellItem* itm)
{
    if (itm)
    {
        itm->m_selected = true;
        if (m_highlight_clear)
        {
            set_highlight_item(itm);
        }
        // a hover hotkey may move the item away: nothing more of it this frame then
        if (TryHoverHotkey(itm))
            return true;
    }
    // under the panel of hotkeys or the comparison no item tells about itself
    if (OverHotkeysPanel() || (m_compare_wnd && m_compare_wnd->IsShown()))
    {
        InfoCurItem(nullptr);
        return true;
    }
    if (Device.dwTimeContinual < itm->FocusReceiveTime() + (m_ItemInfo ? m_ItemInfo->delay : 0))
    {
        return true; // false
    }
    if (CUIDragDropListEx::m_drag_item || m_UIPropertiesBox->IsShown() || !m_item_info_view)
    {
        return true;
    }
    // an open drop-down of orders lies over the grid: the item under it shows no hint
    for (CUIInventoryToolbar* toolbar : m_inventory_tools)
    {
        if (toolbar->SortModesShown())
        {
            InfoCurItem(nullptr);
            return true;
        }
    }

    InfoCurItem(itm);
    return true;
}

bool CUIActorMenu::OnMouseAction(float x, float y, EUIMessages mouse_action)
{
    PruneDeadCells();

    // The comparison is modal: the menu under it takes nothing.
    if (m_compare_wnd && m_compare_wnd->IsShown())
    {
        Frect rect;
        m_compare_wnd->GetAbsoluteRect(rect);
        const Fvector2 cursor = GetUICursor().GetCursorPosition();
        m_compare_wnd->OnMouseAction(cursor.x - rect.lt.x, cursor.y - rect.lt.y, mouse_action);
        return true;
    }

    // the release of a press a hotkey took
    if (m_swallow_armed && mouse_action == m_swallow_up)
    {
        m_swallow_armed = false;
        return true;
    }

    // A click or a turn of the wheel with the modifiers of a hotkey is the hotkey's.
    // A wheel has no release to swallow.
    constexpr std::tuple<EUIMessages, EHotkeyTrigger, EUIMessages, bool> triggers[] = {
        { WINDOW_LBUTTON_DOWN, EHotkeyTrigger::LeftClick, WINDOW_LBUTTON_UP, true },
        { WINDOW_RBUTTON_DOWN, EHotkeyTrigger::RightClick, WINDOW_RBUTTON_UP, true },
        { WINDOW_CBUTTON_DOWN, EHotkeyTrigger::MiddleClick, WINDOW_CBUTTON_UP, true },
        { WINDOW_MOUSE_WHEEL_UP, EHotkeyTrigger::WheelUp, WINDOW_MOUSE_WHEEL_UP, false },
        { WINDOW_MOUSE_WHEEL_DOWN, EHotkeyTrigger::WheelDown, WINDOW_MOUSE_WHEEL_DOWN, false } };
    for (const auto& [message, trigger, release, swallow] : triggers)
    {
        if (mouse_action == message && TryHotkey(trigger))
        {
            m_swallow_up = release;
            m_swallow_armed = swallow;
            return true;
        }
    }

    inherited::OnMouseAction(x, y, mouse_action);
    return true; // no click`s
}

bool CUIActorMenu::OnKeyboardAction(int dik, EUIMessages keyboard_action)
{
    PruneDeadCells();
    InfoCurItem(nullptr);

    // The comparison takes the keys while it is up; a way out closes it alone.
    if (m_compare_wnd && m_compare_wnd->IsShown())
    {
        if (WINDOW_KEY_PRESSED == keyboard_action &&
            (IsBinded(kQUIT, dik) || IsBinded(kINVENTORY, dik) || IsBinded(kUI_BACK, dik, EKeyContext::UI)))
        {
            m_compare_wnd->Close();
            return true;
        }
        m_compare_wnd->OnKeyboardAction(dik, keyboard_action);
        return true;
    }

    // An open drop-down of orders takes every key; a way out closes it alone.
    if (CUIComboBox::AnyOpen())
    {
        if (WINDOW_KEY_PRESSED == keyboard_action && (IsBinded(kQUIT, dik) || IsBinded(kUI_BACK, dik, EKeyContext::UI)))
            CloseSortModes();
        else
            inherited::OnKeyboardAction(dik, keyboard_action);
        return true;
    }

    if (WINDOW_KEY_PRESSED == keyboard_action && TryHotkey(EHotkeyTrigger::Key, dik))
        return true;

    // Y of the gamepad: what the window is about.
    if (dik > XR_CONTROLLER_BUTTON_INVALID && IsBinded(kUI_ACTION_2, dik, EKeyContext::UI) && m_currMenuMode != mmInventory)
    {
        if (WINDOW_KEY_PRESSED == keyboard_action)
            OnPressUserKey(true);
        return true;
    }

    if (IsBinded(kDROP, dik) || (dik > XR_CONTROLLER_BUTTON_INVALID && IsBinded(kUI_ACTION_2, dik, EKeyContext::UI)))
    {
        if (WINDOW_KEY_PRESSED == keyboard_action && CurrentIItem() && !CurrentIItem()->IsQuestItem() &&
            CurrentIItem()->parent_id() == m_pActorInvOwner->object_id())
        {
            SendEvent_Item_Drop(CurrentIItem(), m_pActorInvOwner->object_id());
            SetCurrentItem(nullptr);
        }
        return true;
    }

    if (IsBinded(kSPRINT_TOGGLE, dik))
    {
        if (WINDOW_KEY_PRESSED == keyboard_action)
        {
            if (pInput->iGetAsyncKeyState(SDL_SCANCODE_LCTRL))
            {
                OnPressUserKey(false);
            }
            else
            {
                OnPressUserKey(true);
            }
        }
        return true;
    }

    if (IsBinded(kQUIT, dik) || IsBinded(kINVENTORY, dik) || IsBinded(kUSE, dik) ||
        IsBinded(kUI_BACK, dik, EKeyContext::UI))
    {
        // Escape closes an open drop-down of orders first, the menu on the next press.
        const bool back = IsBinded(kQUIT, dik) || IsBinded(kUI_BACK, dik, EKeyContext::UI);
        if (WINDOW_KEY_PRESSED == keyboard_action && !(back && CloseSortModes()))
            OnBtnExitClicked(this, nullptr);
        return true;
    }

    if (inherited::OnKeyboardAction(dik, keyboard_action))
        return true;

    return false;
}

void CUIActorMenu::PadHints(xr_vector<SPadHint>& hints) const
{
    if (m_compare_wnd && m_compare_wnd->IsShown())
    {
        hints = { { kUI_BACK, "st_pad_back" } };
        return;
    }
    hints = { { kUI_ACCEPT, m_currMenuMode == mmInventory ? "st_pad_use" : "st_pad_drag" }, { kUI_ACTION_1, "st_pad_actions" } };
    switch (m_currMenuMode)
    {
    case mmInventory: hints.push_back({ kUI_ACTION_2, "st_pad_drop" }); break;
    case mmTrade: hints.push_back({ kUI_ACTION_2, "st_pad_deal" }); break;
    case mmDeadBodySearch: hints.push_back({ kUI_ACTION_2, "st_pad_take_all" }); break;
    case mmUpgrade: hints = { { kUI_ACCEPT, "st_pad_select" }, { kUI_ACTION_2, "st_pad_upgrade" } }; break;
    default: break;
    }
    hints.push_back({ kUI_BACK, "st_pad_back" });
}

void CUIActorMenu::OnPressUserKey(bool take)
{
    switch (m_currMenuMode)
    {
    case mmUndefined: break;
    case mmInventory: break;
    case mmTrade:
    {
        if (m_pPartnerInvOwner->Character().barter)
        {
            OnBtnPerformTrade(this, nullptr);
            break;
        }

        const bool has_items_to_buy = m_pLists[eTradePartnerList]->ItemsCount() != 0;
        const bool has_items_to_sell = m_pLists[eTradeActorList]->ItemsCount() != 0;

        if (has_items_to_buy && (!has_items_to_sell || take))
            OnBtnPerformTradeBuy(this, nullptr);
        else if (has_items_to_sell)
            OnBtnPerformTradeSell(this, nullptr);
        break;
    }
    case mmUpgrade: TrySetCurUpgrade(); break;
    case mmDeadBodySearch:
    {
        if (take)
            TakeAllFromPartner(this, nullptr);
        else
            StoreAllToPartner(this, nullptr);
        break;
    }
    default: R_ASSERT(0); break;
    }
}

void CUIActorMenu::OnBtnExitClicked(CUIWindow* w, void* d)
{
    g_btnHint->Discard();
    HideDialog();
}

void CUIActorMenu::OnMesBoxYes(CUIWindow*, void*)
{
    switch (m_currMenuMode)
    {
    case mmUndefined: break;
    case mmInventory: break;
    case mmTrade: break;
    case mmUpgrade:
    {
        if (m_repair_mode)
        {
            RepairEffect_CurItem();
            m_repair_mode = false;
        }
        else if (m_pUpgradeWnd)
        {
            m_pUpgradeWnd->OnMesBoxYes();
        }
        break;
    }
    case mmDeadBodySearch: break;
    default: R_ASSERT(0); break;
    }
    UpdateItemsPlace();
}

void CUIActorMenu::OnMesBoxNo(CUIWindow*, void*)
{
    switch (m_currMenuMode)
    {
    case mmUndefined: break;
    case mmInventory: break;
    case mmTrade: break;
    case mmUpgrade: m_repair_mode = false; break;
    case mmDeadBodySearch: break;
    default: R_ASSERT(0); break;
    }
    UpdateItemsPlace();
}
