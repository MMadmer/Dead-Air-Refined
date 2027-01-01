#include "pch.hpp"
#include "xrInterface/Views/Inventory/UIActorMenu.h"
#include "xrInterface/Stage/PadStage.h"

#include "xrEngine/xr_input.h"
#include "xrEngine/xr_level_controller.h"
#include "xrInterface/Views/Inventory/BagWindowLook.h"
#include "xrInterface/Views/Inventory/UIActorMenuBargain.h"
#include "xrInterface/Views/Inventory/UIActorMenuSearch.h"
#include "xrInterface/Views/Items/UICellItem.h"
#include "xrInterface/Views/Items/UIDragDropListEx.h"
#include "xrInterface/Views/Items/UIDragDropReferenceList.h"
#include "xrInterface/Views/Items/UIItemInfo.h"
#include "xrUICore/Buttons/UIBtnHint.h"
#include "xrUICore/ComboBox/UIComboBox.h"
#include "xrUICore/Cursor/UICursor.h"
#include "xrUICore/PropertiesBox/UIPropertiesBox.h"
#include "xrUICore/Static/UIPadGlyph.h"
#include "xrUICore/Static/UIStatic.h"

namespace
{
// A sign at the left lower corner of the thing in the hand.
class CUITrashIcon final : public ICustomDrawDragItem
{
    CUIStatic& m_icon;

public:
    explicit CUITrashIcon(CUIStatic& icon) : m_icon(icon) {}

    void OnDraw(CUIDragItem* drag_item) override
    {
        const Fvector2 at = drag_item->GetWndPos();
        m_icon.SetWndPos({at.x - m_icon.GetWidth(), at.y + drag_item->GetHeight()});
        m_icon.Paint();
    }
};
} // namespace

bool CUIActorMenu::AllowItemDrops(EDDListType from, EDDListType to)
{
    const auto one_of = [from](std::initializer_list<EDDListType> lists) { return std::ranges::contains(lists, from); };
    switch (to)
    {
    case iTrashSlot: return one_of({iActorBag, iActorSlot, iActorBelt, iQuickSlot});
    case iActorSlot: return one_of({iActorBag, iActorSlot, iActorTrade, iDeadBodyBag, iActorBelt});
    case iActorBag: return one_of({iActorSlot, iActorBelt, iActorTrade, iDeadBodyBag, iActorBag, iQuickSlot});
    case iActorBelt: return one_of({iActorBag, iActorTrade, iDeadBodyBag, iActorBelt});
    case iActorTrade: return one_of({iActorSlot, iActorBag, iActorBelt, iActorTrade, iQuickSlot});
    case iPartnerTradeBag:
    case iPartnerTrade: return one_of({iPartnerTrade, iPartnerTradeBag});
    case iDeadBodyBag: return one_of({iActorSlot, iActorBag, iActorBelt, iDeadBodyBag});
    case iQuickSlot: return one_of({iActorBag, iActorTrade, iQuickSlot});
    default: return false;
    }
}

bool CUIActorMenu::MayTake(CUICellItem* cell, CUIDragDropListEx* list)
{
    const EDDListType from = GetListType(cell->OwnerList()), to = GetListType(list);
    if (!AllowItemDrops(from, to))
        return false;
    // Another place of the same list, or a quick slot that is emptied.
    if (cell->OwnerList() == list || from == iQuickSlot)
        return true;
    u16 slot = ui::places::Own;
    if (to == iActorSlot && !SlotOfList(list, slot))
        return false;
    return ui::inventory().may(cell->id(), to, slot);
}

void CUIActorMenu::OnDragItemOnTrash(CUIDragItem* item, bool b_receive)
{
    const CUICellItem* const cell = item->ParentItem();
    const bool goes = b_receive && cell && !cell->view().quest;
    item->SetCustomDraw(goes ? xr_new<CUITrashIcon>(*m_trash_sign) : nullptr);
}

u16 CUIActorMenu::DroppedOnto(CUIDragDropListEx* old_owner, CUIDragDropListEx* new_owner)
{
    // A place of one thing is all of it.
    if (new_owner->ItemsCount() == 1 && (old_owner == new_owner || GetListType(new_owner) == iActorSlot))
        return new_owner->GetItemIdx(0)->id();
    return ThingUnderHand(*old_owner);
}

// The thing under the cursor; the corner of the picture in the hand counts when the cursor is over an empty cell.
u16 CUIActorMenu::ThingUnderHand(CUIDragDropListEx& list)
{
    CUICellContainer* const grid = list.GetContainer();
    for (const Fvector2& at : {GetUICursor().GetCursorPosition(), list.GetDragItemPosition()})
    {
        const Ivector2 place = grid->PickCell(at);
        if (!grid->ValidCell(place))
            continue;
        const CUICell& cell = grid->GetCellAt(place);
        if (!cell.Empty())
            return cell.m_item->id();
    }
    return ui::ItemView::NoObject;
}

// True: everything is done; false: the thing takes its new place in the same list.
bool CUIActorMenu::OnItemDrop(CUICellItem* itm)
{
    InfoCurItem(nullptr);
    CUIDragDropListEx* const old_owner = itm->OwnerList();
    CUIDragDropListEx* const new_owner =
        CUIDragDropListEx::m_drag_item ? CUIDragDropListEx::m_drag_item->BackList() : nullptr;
    if (!old_owner || !new_owner)
        return false;

    const ui::Inventory& inventory = ui::inventory();
    const EDDListType to = GetListType(new_owner), from = GetListType(old_owner);
    if (!AllowItemDrops(from, to))
        return true;
    // the quick slots empty and swap themselves
    if (from == iQuickSlot)
        return false;
    if (const u16 under = ThingUnderHand(*new_owner);
        under != ui::ItemView::NoObject && under != itm->id() && inventory.put_into(itm->id(), under))
    {
        SetCurrentItem(nullptr);
        return true;
    }
    if (old_owner == new_owner)
    {
        if (const u16 onto = DroppedOnto(old_owner, new_owner); onto != ui::ItemView::NoObject)
            inventory.taken_over(CurrentId(), onto, from, to);
        return false;
    }

    const u16 id = itm->id();
    pcstr refusal = "";
    switch (to)
    {
    case iTrashSlot:
        if (itm->view().quest)
            return true;
        refusal = inventory.drop({id});
        SetCurrentItem(nullptr);
        break;
    case iActorSlot:
        if (u16 slot; SlotOfList(new_owner, slot))
            refusal = inventory.move(id, to, slot);
        break;
    case iQuickSlot:
    {
        const Ivector2 place = new_owner->PickCell(new_owner->GetDragItemPosition());
        if (new_owner->GetContainer()->ValidCell(place) && inventory.may(id, to, ui::places::Own))
            refusal = inventory.set_quick(u8(new_owner->CellsCapacity().x * place.y + place.x), itm->view().section);
        break;
    }
    default:
        new_owner->Expect(id, new_owner->PickCell(new_owner->GetDragItemPosition()));
        refusal = inventory.move(id, to, ui::places::Own);
        break;
    }
    const bool moved = !refusal;

    // An addon dropped on the place of a weapon goes onto it.
    if (!moved && from == iActorBag && new_owner->ItemsCount() == 1 &&
        !inventory.put_onto(id, new_owner->GetItemIdx(0)->id()))
    {
        refusal = nullptr;
        SetCurrentItem(nullptr);
    }

    const u16 onto = moved && to == iActorSlot ? id : DroppedOnto(old_owner, new_owner);
    if (onto == ui::ItemView::NoObject || !inventory.taken_over(CurrentId(), onto, from, to))
        Refused(refusal);
    return true;
}

bool CUIActorMenu::OnItemStartDrag(CUICellItem*)
{
    InfoCurItem(nullptr);
    return false;
}

bool CUIActorMenu::OnItemDbClick(CUICellItem* itm)
{
    SetCurrentItem(itm);
    InfoCurItem(nullptr);
    Refused(ui::inventory().send(itm->id(), GetListType(itm->OwnerList())));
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
    if (itm->id() != ui::ItemView::NoObject)
        ui::inventory().looked_at(itm->id());
    return true;
}

bool CUIActorMenu::OnItemFocusLost(CUICellItem* itm)
{
    itm->m_selected = false;
    InfoCurItem(nullptr);
    clear_highlight_lists();
    if (itm->id() != ui::ItemView::NoObject)
        ui::inventory().looked_away(itm->id());
    return true;
}

bool CUIActorMenu::OnItemFocusedUpdate(CUICellItem* itm)
{
    itm->m_selected = true;
    if (m_highlight_clear)
        set_highlight_item(itm);
    // a hover hotkey may move the item away: nothing more of it this frame then
    if (TryHoverHotkey(itm))
        return true;

    // Under what lies over the grids no item tells about itself.
    if (OverHotkeysPanel() || GridsCovered())
    {
        InfoCurItem(nullptr);
        return true;
    }
    if (Device.dwTimeContinual < itm->FocusReceiveTime() + (m_ItemInfo ? m_ItemInfo->delay : 0))
        return true;
    if (CUIDragDropListEx::m_drag_item || m_UIPropertiesBox->IsShown() || !m_item_info_view)
        return true;

    InfoCurItem(itm);
    return true;
}

bool CUIActorMenu::OnMouseAction(float x, float y, EUIMessages mouse_action)
{
    // the release of a press a hotkey took
    if (m_swallow_armed && mouse_action == m_swallow_up)
    {
        m_swallow_armed = false;
        return true;
    }

    const bool wheel = mouse_action == WINDOW_MOUSE_WHEEL_UP || mouse_action == WINDOW_MOUSE_WHEEL_DOWN;
    const bool stick = wheel && UIPadGlyph::InUse();
    // A click or a turn of the wheel with the modifiers of a hotkey is the hotkey's; the stick only scrolls. A wheel has no
    // release to swallow.
    constexpr std::tuple<EUIMessages, EHotkeyTrigger, EUIMessages, bool> triggers[] = {
        {WINDOW_LBUTTON_DOWN, EHotkeyTrigger::LeftClick, WINDOW_LBUTTON_UP, true},
        {WINDOW_RBUTTON_DOWN, EHotkeyTrigger::RightClick, WINDOW_RBUTTON_UP, true},
        {WINDOW_CBUTTON_DOWN, EHotkeyTrigger::MiddleClick, WINDOW_CBUTTON_UP, true},
        {WINDOW_MOUSE_WHEEL_UP, EHotkeyTrigger::WheelUp, WINDOW_MOUSE_WHEEL_UP, false},
        {WINDOW_MOUSE_WHEEL_DOWN, EHotkeyTrigger::WheelDown, WINDOW_MOUSE_WHEEL_DOWN, false}};
    for (const auto& [message, trigger, release, swallow] : triggers)
    {
        if (mouse_action == message && !stick && TryHotkey(trigger))
        {
            m_swallow_up = release;
            m_swallow_armed = swallow;
            return true;
        }
    }

    inherited::OnMouseAction(x, y, mouse_action);
    return true; // no click`s
}

// A long card of a thing goes before the grid under it, and a push that began in the card ends there.
bool CUIActorMenu::ScrollAt(const Fvector2& at, const float by)
{
    const bool card = m_ItemInfo && m_ItemInfo->shown() != ui::ItemView::NoObject;
    if (card && (m_ItemInfo->Scroll(by) || Device.dwTimeContinual - m_card_read_at < g_bag_window_look->card_push))
    {
        m_card_read_at = Device.dwTimeContinual;
        return true;
    }
    return inherited::ScrollAt(at, by);
}

bool CUIActorMenu::OnKeyboardAction(int dik, EUIMessages keyboard_action)
{
    InfoCurItem(nullptr);
    const bool pressed = keyboard_action == WINDOW_KEY_PRESSED;
    const bool back = IsBinded(kQUIT, dik) || IsBinded(kUI_BACK, dik, EKeyContext::UI);

    // An open drop-down of orders takes every key; a way out closes it alone.
    if (CUIComboBox::AnyOpen())
    {
        if (pressed && back)
            CloseSortModes();
        else
            inherited::OnKeyboardAction(dik, keyboard_action);
        return true;
    }

    // What is carried by the gamepad, or the menu of a thing, has the buttons.
    if (GetKeyboardCapturer())
        return inherited::OnKeyboardAction(dik, keyboard_action);

    if (pressed && TryHotkey(EHotkeyTrigger::Key, dik))
        return true;

    // A button of the gamepad that means something in a window does not also mean what it does in the game.
    const auto of_game = [dik, own = CPadStage::IsButton(dik) && GetBindedAction(dik, EKeyContext::UI) != kNOTBINDED](EGameActions action)
    { return !own && IsBinded(action, dik); };

    if (of_game(kDROP))
    {
        if (CUICellItem* const cell = m_pCurrentCellItem; pressed && cell)
            DropCell(cell, false);
        return true;
    }

    if (of_game(kSPRINT_TOGGLE))
    {
        if (pressed)
            OnPressUserKey(!pInput->iGetAsyncKeyState(SDL_SCANCODE_LCTRL));
        return true;
    }

    if (back || of_game(kINVENTORY) || of_game(kUSE))
    {
        // Escape closes an open drop-down of orders first, the menu on the next press.
        if (pressed && !(back && CloseSortModes()))
            HideDialog();
        return true;
    }

    return inherited::OnKeyboardAction(dik, keyboard_action);
}

void CUIActorMenu::InitInput()
{
    AddInput({.action = kUI_CLICK_2, .words = "st_pad_other_side", .act = [this](int) { StepPane(); },
        .can = [this] { return !CUIDragDropListEx::m_drag_item && !GridsCovered() && MayStepPane(); }, .left = true});
}

void CUIActorMenu::SyncInput()
{
    m_bargain->SetSide(m_other_side);
    m_search->SetSide(m_other_side);

    const auto under_cursor = [this]() -> CUICellItem*
    {
        CUICellItem* const cell = GridsCovered() || CUIDragDropListEx::m_drag_item ? nullptr : CellUnderCursor();
        const EDDListType list = cell ? GetListType(cell->OwnerList()) : iInvalid;
        const bool own = list == iActorBag || list == iActorSlot || list == iActorBelt;
        return own && !cell->view().quest ? cell : nullptr;
    };
    // At the bench the button is the repair's.
    if (m_currMenuMode == mmUpgrade)
        RemoveInput(kUI_ACTION_1);
    else
    {
        AddInput({.action = kUI_ACTION_1, .words = "st_pad_actions",
            .can = [this] { return !CUIDragDropListEx::m_drag_item && !GridsCovered() && HasActs(); }});
    }
    if (m_currMenuMode == mmInventory)
    {
        AddInput({.action = kUI_ACTION_2, .words = "st_pad_drop",
            .act =
                [this, under_cursor](int)
            {
                if (CUICellItem* const cell = under_cursor())
                    DropCell(cell, false);
            },
            .can = [under_cursor] { return under_cursor() != nullptr; }});
    }
    else if (m_currMenuMode == mmDeadBodySearch && !m_other_side)
    {
        AddInput({.action = kUI_ACTION_2, .words = "st_pad_store_all", .act = [this](int) { StoreAllToPartner(); },
            .can =
                [] { return !CUIDragDropListEx::m_drag_item && ui::inventory().storing && !ui::inventory().bag.Empty(); }});
    }
    // The sign stands on the button of the deal and of the search.
    else
        RemoveInput(kUI_ACTION_2);
}

void CUIActorMenu::OnPressUserKey(bool take)
{
    switch (m_currMenuMode)
    {
    case mmTrade: m_bargain->DealAll(take); break;
    case mmUpgrade: TrySetCurUpgrade(); break;
    case mmDeadBodySearch:
        if (take)
            TakeAllFromPartner();
        else
            StoreAllToPartner();
        break;
    default: break;
    }
}
