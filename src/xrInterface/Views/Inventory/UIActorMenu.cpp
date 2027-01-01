#include "pch.hpp"
#include "xrInterface/Views/Inventory/UIActorMenu.h"

#include "xrInterface/Model/Workshop.h"
#include "xrInterface/Stage/UIHintStrip.h"
#include "xrInterface/Views/Inventory/BagWindowLook.h"
#include "xrInterface/Views/Inventory/UIActorMenuBag.h"
#include "xrInterface/Views/Inventory/UIActorMenuBargain.h"
#include "xrInterface/Views/Inventory/UIActorMenuHotkeys.h"
#include "xrInterface/Views/Inventory/UIActorMenuOutfit.h"
#include "xrInterface/Views/Inventory/UIActorMenuSearch.h"
#include "xrInterface/Views/Inventory/UIContainerWnd.h"
#include "xrInterface/Views/Inventory/UIInventoryUpgradeWnd.h"
#include "xrInterface/Views/Items/UICellItem.h"
#include "xrInterface/Views/Items/UIDragDropListEx.h"
#include "xrInterface/Views/Items/UIDragDropReferenceList.h"
#include "xrInterface/Views/Items/UIItemCompare.h"
#include "xrInterface/Views/Items/UIItemInfo.h"
#include "xrInterface/Views/Talk/UIMessageBoxEx.h"
#include "xrUICore/Buttons/UIBtnHint.h"
#include "xrUICore/Cursor/UICursor.h"
#include "xrUICore/ListBox/UIListBoxItem.h"
#include "xrUICore/PropertiesBox/UIPropertiesBox.h"
#include "xrUICore/Static/UIPadGlyph.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/ui_focus.h"

namespace
{
void add_stack(xr_vector<u16>& things, const CUICellItem& cell)
{
    things.push_back(cell.id());
    for (u32 i = 0; i < cell.ChildsCount(); ++i)
        things.push_back(cell.Child(i)->id());
}

xr_vector<u16> stack_of(const CUICellItem& cell)
{
    xr_vector<u16> stack;
    add_stack(stack, cell);
    return stack;
}

CUICellItem* first_shown(CUIDragDropListEx* list)
{
    if (!list || !list->IsShown())
        return nullptr;
    for (CUIWindow* cell : list->GetContainer()->GetChildWndList())
    {
        if (cell->IsShown())
            return static_cast<CUICellItem*>(cell);
    }
    return nullptr;
}
} // namespace

void CUIActorMenu::SetActor(u16 id)
{
    m_actor = id;
    ui::inventory().with_actor(id);
}

void CUIActorMenu::SetPartner(u16 id)
{
    m_partner = id;
    if (id != ui::PersonView::Nobody)
        m_box = ui::PersonView::Nobody;
    ui::inventory().with_partner(id);
}

void CUIActorMenu::SetInvBox(u16 id)
{
    m_box = id;
    if (id != ui::PersonView::Nobody)
        m_partner = ui::PersonView::Nobody;
    ui::inventory().with_box(id);
}

u16 CUIActorMenu::Searched() const { return m_partner != ui::PersonView::Nobody ? m_partner : m_box; }

void CUIActorMenu::SetMenuMode(EMenuMode mode)
{
    SetCurrentItem(nullptr);
    if (m_hint_wnd)
        m_hint_wnd->set_text(nullptr);

    if (mode != m_currMenuMode)
    {
        ui::Inventory& inventory = ui::inventory();

        // A filter, a pending sort and the picks of a comparison belong to the window they were made in.
        ResetInventoryTools();
        ClearPicks();
        m_swallow_armed = false;
        m_pending_hover = {};
        m_focus_next.clear();
        if (m_compare_wnd && m_compare_wnd->IsShown())
            m_compare_wnd->Close();
        if (m_container_wnd && m_container_wnd->IsShown())
            m_container_wnd->HideDialog();
        clear_highlight_lists();

        if (m_currMenuMode == mmUpgrade)
            DeInitUpgradeMode();
        if (m_currMenuMode != mmUndefined)
            inventory.closed(m_currMenuMode);
        m_currMenuMode = mode;
        ClearLists();
        m_pMouseCapturer = nullptr;
        m_UIPropertiesBox->Hide();

        if (mode != mmUndefined)
        {
            inventory.opened(mode);
            // The scripts of the opening may have closed the window, or opened it another way.
            if (m_currMenuMode != mode)
                return;
        }
        m_other_side = false;
        std::ranges::fill(m_stood, SStood{});
        ShowParts();
        SyncInput();
        if (mode == mmUpgrade)
            InitUpgradeMode();
        if (mode != mmUndefined)
        {
            m_session = inventory.session;
            m_shown.Forget();
            ShowThings();
        }
        inventory.told(mode);
    }

    if (m_pQuickSlot)
        m_pQuickSlot->UpdateLabels();
    SyncInventoryTools();
    SyncHotkeys();
}

void CUIActorMenu::ShowParts()
{
    const EMenuMode mode = m_currMenuMode;
    const bool wide = mode == mmTrade || mode == mmDeadBodySearch || AtBench();
    ShowIfExist(m_LeftBackground, wide);
    ShowIfExist(m_frame, !AtBench());
    ShowIfExist(m_other_frame, wide && !AtBench());
    ShowIfExist(m_bench_frame, AtBench());
    ShowIfExist(m_pLists[eTrashList], mode == mmInventory);
    m_bargain->ShowFor(mode);
    m_search->ShowFor(mode);
    m_bag->ShowFor(mode);
    m_outfit->ShowFor(mode);
    if (CUIHintStrip* const strip = HintStrip(); strip && m_strip_wide.width() > 0.f)
        strip->SetWndRect(wide ? m_strip_wide : m_strip_narrow);
}

void CUIActorMenu::ShowThings()
{
    ui::Inventory& inventory = ui::inventory();
    inventory.Refresh();
    // Another one is searched, or the window opens again: nothing of the last time stays.
    if (m_session != inventory.session)
    {
        m_session = inventory.session;
        SetCurrentItem(nullptr);
        ClearLists();
        m_shown.Forget();
    }
    m_shown.Show(inventory);
}

void CUIActorMenu::ClearLists()
{
    for (int id = 0; id < eListCount; ++id)
    {
        // the bag of a search is the one of the inventory
        if (m_pLists[id] && id != eSearchLootActorBagList)
            m_pLists[id]->ClearAll(true);
    }
    if (m_pQuickSlot)
        m_pQuickSlot->Show(std::span<const ui::QuickSlotView>{});
}

xr_vector<ui::ItemView> CUIActorMenu::PaneItems(EInventoryPane pane)
{
    const ui::Inventory& inventory = ui::inventory();
    const bool own = pane == EInventoryPane::Actor;
    // the list may be of a moment before the things were taken away
    const xr_vector<u16>& leaving = ui::inventory_tools().leaving;
    const bool bench = m_currMenuMode == mmUpgrade;

    xr_vector<ui::ItemView> items;
    const auto add = [&](const ui::ItemView& item)
    {
        if (!std::ranges::contains(leaving, item.id) && (!bench || ui::workshop().fits(item.id)))
            items.push_back(item);
    };
    for (const auto& row : (own ? inventory.bag : inventory.theirs).Rows())
        add(row.value);
    if (!own)
        return items;
    for (const auto& row : inventory.slots.Rows())
    {
        const ui::SlotView& place = row.value;
        if (place.item.id != ui::ItemView::NoObject && GetListType(GetSlotList(place.slot)) != iActorSlot)
        {
            add(place.item);
            std::ranges::for_each(place.with, add);
        }
    }
    return items;
}

void CUIActorMenu::ShowPane(EInventoryPane pane)
{
    if (CUIDragDropListEx* const list = GetInventoryPaneList(pane))
        list->Show(PaneItems(pane));
}

void CUIActorMenu::PlaySnd(eActorMenuSndAction a)
{
    const u32 now = Device.dwTimeContinual;
    // A command of the window and the deed it was done by make one sound.
    if (!sounds[a]._handle() || (m_sound_at[a] && now - m_sound_at[a] < g_bag_window_look->sounds_apart))
        return;
    m_sound_at[a] = now;
    sounds[a].play(nullptr, sm_2D | sm_IgnoreTimeFactor);
}

void CUIActorMenu::PlayDeeds()
{
    for (const auto& row : ui::inventory().deeds.Rows())
    {
        const ui::DoneView& deed = row.value;
        if (deed.number <= m_deeds)
            continue;
        m_deeds = deed.number;
        switch (deed.deed)
        {
        case ui::Deed::ToSlot: PlaySnd(eItemToSlot); break;
        case ui::Deed::ToBelt: PlaySnd(eItemToBelt); break;
        case ui::Deed::ToBag: PlaySnd(eItemToRuck); break;
        case ui::Deed::Dropped: PlaySnd(eDropItem); break;
        case ui::Deed::Attached: PlaySnd(eAttachAddon); break;
        case ui::Deed::Detached: PlaySnd(eDetachAddon); break;
        case ui::Deed::Used: PlaySnd(eItemUse); break;
        }
    }
}

void CUIActorMenu::SendMessage(CUIWindow* pWnd, s16 msg, void* pData) { CUIWndCallback::OnEvent(pWnd, msg, pData); }

void CUIActorMenu::Show(bool status)
{
    inherited::Show(status);
    // a press a hotkey took and the menu lost before its release
    m_swallow_armed = false;
    m_pending_hover = {};
    m_hover_refused = ui::ItemView::NoObject;
    if (status)
    {
        SetMenuMode(m_currMenuMode);
        PlaySnd(eSndOpen);
    }
    else
    {
        g_btnHint->Discard();
        PlaySnd(eSndClose);
        SetMenuMode(mmUndefined);
        SetDistanceExempt(false);
    }
}

void CUIActorMenu::Draw()
{
    inherited::Draw();

    if (m_ItemInfo && m_ItemInfo->IsShown())
        m_ItemInfo->Paint();
    if (m_hint_drawn)
        m_hint_wnd->Paint();
}

void CUIActorMenu::Update()
{
    if (m_currMenuMode != mmUndefined)
    {
        UpdatePendingSort();
        SyncInventoryTools();
        ShowThings();
        PrunePicks();

        if (ui::inventory().over)
        {
            HideDialog();
            return;
        }
    }

    inherited::Update();
    RunPendingHover();
    UpdateFocus();

    if (m_ItemInfo && m_ItemInfo->IsShown())
        m_ItemInfo->Update();
    if (m_hint_wnd)
    {
        m_hint_wnd->Update();
        Change(m_hint_drawn, m_hint_wnd->is_visible());
    }
}

void CUIActorMenu::UpdateFocus()
{
    if (!UIPadGlyph::InUse())
    {
        m_focus_next.clear();
        return;
    }

    if (!m_focus_next.empty() && !CUIDragDropListEx::m_drag_item)
    {
        CUICellItem* to = nullptr;
        for (const u16 id : m_focus_next)
        {
            to = CellOfItem(id);
            if (to && to->IsShown() && GetListType(to->OwnerList()) == iActorBag)
                break;
            to = nullptr;
        }
        m_focus_next.clear();
        if (to)
            UI().Focus().SetFocused(to);
        else
            FocusOn(GetListByType(iActorBag));
    }

    // Between the lists, over a button, the side stays as it was.
    CUIDragDropListEx* const list = FocusedList();
    if (!list)
        return;
    const bool other_side = OfOtherSide(list);
    if (other_side != m_other_side)
    {
        m_other_side = other_side;
        SyncInput();
    }
}

bool CUIActorMenu::OfOtherSide(CUIDragDropListEx* list)
{
    const EDDListType type = GetListType(list);
    return type == iDeadBodyBag || type == iPartnerTradeBag || type == iPartnerTrade;
}

bool CUIActorMenu::NeedCenterCursor() const
{
    CUIDragDropListEx* bag{};
    switch (m_currMenuMode)
    {
    case mmInventory:
    case mmUpgrade: bag = m_pLists[eInventoryBagList]; break;
    case mmTrade: bag = m_pLists[eTradeActorBagList]; break;
    case mmDeadBodySearch: bag = m_pLists[eSearchLootActorBagList]; break;
    default: break;
    }
    return bag ? !bag->ItemsCount() : inherited::NeedCenterCursor();
}

CUIWindow* CUIActorMenu::PadEntry()
{
    // A search is about what the other one has.
    CUICellItem* cell = m_currMenuMode == mmDeadBodySearch ? first_shown(m_pLists[eSearchLootBagList]) : nullptr;
    return cell ? cell : first_shown(GetListByType(iActorBag));
}

CUIDragDropListEx* CUIActorMenu::FocusedList() const
{
    const CUIWindow* window = UI().Focus().GetFocused();
    for (; window && window != this; window = window->GetParent())
    {
        if (window == m_pQuickSlot)
            return m_pQuickSlot;
        for (CUIDragDropListEx* const list : m_pLists)
        {
            if (list && window == list)
                return list;
        }
    }
    return nullptr;
}

bool CUIActorMenu::FocusOn(CUIDragDropListEx* list)
{
    const CUICellItem* const cell = first_shown(list);
    if (cell)
        UI().Focus().SetFocused(cell);
    return cell != nullptr;
}

bool CUIActorMenu::OnSide(size_t side, const std::function<bool(CUIDragDropListEx*)>& fits) const
{
    const auto any = [&](std::initializer_list<eActorMenuListType> lists)
    { return std::ranges::any_of(lists, [&](eActorMenuListType id) { return m_pLists[id] && fits(m_pLists[id]); }); };
    switch (m_currMenuMode)
    {
    case mmTrade: return side ? any({eTradePartnerBagList, eTradePartnerList}) : any({eTradeActorBagList, eTradeActorList});
    case mmDeadBodySearch: return any({side ? eSearchLootBagList : eSearchLootActorBagList});
    default: break;
    }
    if (!side)
        return any({eInventoryBagList});
    bool found = false;
    EachPlace([&](const eActorMenuListType id) { found = found || (m_pLists[id] && fits(m_pLists[id])); });
    return found || (m_pQuickSlot && fits(m_pQuickSlot));
}

// From a button the way is to the bag.
size_t CUIActorMenu::OtherSide() const
{
    CUIDragDropListEx* const now = FocusedList();
    return !now || OnSide(1, [now](CUIDragDropListEx* list) { return list == now; }) ? 0 : 1;
}

bool CUIActorMenu::MayStepPane() const
{
    const size_t to = OtherSide();
    return (to && m_currMenuMode == mmUpgrade) || OnSide(to, [](CUIDragDropListEx* list) { return first_shown(list) != nullptr; });
}

void CUIActorMenu::StepPane()
{
    auto& focus = UI().Focus();
    const size_t to = OtherSide();
    if (CUIDragDropListEx* const now = FocusedList())
        m_stood[1 - to] = {now, focus.GetFocused()->GetAbsoluteCenterPos()};

    // The bench has no list to enter.
    if (to && m_currMenuMode == mmUpgrade && m_pUpgradeWnd)
    {
        if (CUIWindow* const entry = m_pUpgradeWnd->PadEntry())
        {
            focus.SetFocused(entry);
            return;
        }
    }
    if (const auto& [list, at] = m_stood[to]; list && list->IsShown())
    {
        if (const CUIWindow* const cell = focus.Nearest(at, list))
        {
            focus.SetFocused(cell);
            return;
        }
    }
    std::ignore = OnSide(to, [this](CUIDragDropListEx* list) { return FocusOn(list); });
}

EDDListType CUIActorMenu::GetListType(CUIDragDropListEx* l)
{
    if (!l)
        return iInvalid;
    if (l == m_pQuickSlot)
        return iQuickSlot;
    const auto it = std::ranges::find(m_pLists, l);
    if (it == std::end(m_pLists))
        return iInvalid;
    switch (eActorMenuListType(it - std::begin(m_pLists)))
    {
    case eInventoryBagList:
    case eTradeActorBagList:
    case eSearchLootActorBagList: return iActorBag;
    case eInventoryBeltList: return iActorBelt;
    case eTradeActorList: return iActorTrade;
    case eTradePartnerBagList: return iPartnerTradeBag;
    case eTradePartnerList: return iPartnerTrade;
    case eSearchLootBagList: return iDeadBodyBag;
    case eTrashList: return iTrashSlot;
    default: return iActorSlot;
    }
}

CUIDragDropListEx* CUIActorMenu::GetListByType(EDDListType t)
{
    switch (t)
    {
    case iActorBag:
        if (m_currMenuMode == mmTrade)
            return m_pLists[eTradeActorBagList];
        return m_pLists[m_currMenuMode == mmDeadBodySearch ? eSearchLootActorBagList : eInventoryBagList];
    case iDeadBodyBag: return m_pLists[eSearchLootBagList];
    case iActorBelt: return m_pLists[eInventoryBeltList];
    default: return nullptr;
    }
}

CUIDragDropListEx* CUIActorMenu::GetSlotList(u16 slot_idx)
{
    CUIDragDropListEx* own = nullptr;
    switch (slot_idx)
    {
    case ui::places::Knife: own = m_pLists[eInventoryKnifeList]; break;
    case ui::places::First: own = m_pLists[eInventoryPistolList]; break;
    case ui::places::Second: own = m_pLists[eInventoryAutomaticList]; break;
    case ui::places::Grenade: own = m_pLists[eInventoryGrenadeList]; break;
    case ui::places::Sidearm: own = m_pLists[eInventorySidearmList]; break;
    case ui::places::Outfit: own = m_pLists[eInventoryOutfitList]; break;
    case ui::places::Detector: own = m_pLists[eInventoryDetectorList]; break;
    case ui::places::Helmet: own = m_pLists[eInventoryHelmetList]; break;
    case ui::places::Binocular: own = m_pLists[eInventoryBinocularList]; break;
    case ui::places::Backpack: own = m_pLists[eInventoryBackpackList]; break;
    default:
    {
        const auto& extra = ui::inventory().extra_places;
        for (size_t i = 0; i < extra.size() && eExtraList + i < eListCount; ++i)
        {
            if (extra[i].slot == slot_idx)
                own = m_pLists[eExtraList + i];
        }
    }
    }
    return own ? own : GetListByType(iActorBag);
}

bool CUIActorMenu::SlotOfList(const CUIDragDropListEx* list, u16& slot) const
{
    constexpr std::pair<eActorMenuListType, u16> places[] = {{eInventoryKnifeList, ui::places::Knife},
        {eInventoryPistolList, ui::places::First}, {eInventoryAutomaticList, ui::places::Second},
        {eInventoryGrenadeList, ui::places::Grenade}, {eInventorySidearmList, ui::places::Sidearm},
        {eInventoryOutfitList, ui::places::Outfit}, {eInventoryDetectorList, ui::places::Detector},
        {eInventoryHelmetList, ui::places::Helmet}, {eInventoryBinocularList, ui::places::Binocular},
        {eInventoryBackpackList, ui::places::Backpack}};
    for (const auto& [id, place] : places)
    {
        if (!list || m_pLists[id] != list)
            continue;
        slot = place;
        return true;
    }
    const auto& extra = ui::inventory().extra_places;
    for (size_t i = 0; i < extra.size() && eExtraList + i < eListCount; ++i)
    {
        if (!list || m_pLists[eExtraList + i] != list)
            continue;
        slot = extra[i].slot;
        return true;
    }
    return false;
}

u16 CUIActorMenu::CurrentId() const
{
    return m_pCurrentCellItem ? m_pCurrentCellItem->id() : ui::ItemView::NoObject;
}

void CUIActorMenu::SetCurrentItem(CUICellItem* itm)
{
    m_pCurrentCellItem = itm;
    if (!itm)
        InfoCurItem(nullptr);
    TryHidePropertiesBox();
    if (m_currMenuMode == mmUpgrade)
        SetupUpgradeItem();
}

// False: the card stands beside the thing, as there is no place for it or it would cover what is chosen.
bool CUIActorMenu::PlaceInfo()
{
    const CUIWindow* const chosen = UIPadGlyph::InUse() ? UI().Focus().GetFocused() : nullptr;
    const SInfoPlace& place = m_info_places[m_currMenuMode];
    if (!chosen || (m_hotkeys_panel && m_hotkeys_panel->IsShown()) || (m_currMenuMode == mmUpgrade && m_upgrade_selected))
        return false;

    const float height = m_ItemInfo->GetHeight();
    const auto fits = [&](float top) { return top + height <= place.room.rb.y; };
    const auto top = std::ranges::find_if(place.tops.rbegin(), place.tops.rend(), fits);
    if (top == place.tops.rend())
        return false;

    Frect at;
    const Frect taken{{place.room.lt.x, *top}, {place.room.rb.x, place.tops.size() > 1 ? place.room.rb.y : *top + height}};
    chosen->GetAbsoluteRect(at);
    if (taken.intersected(at))
        return false;
    m_ItemInfo->SetWndPos({(taken.lt.x + taken.rb.x - m_ItemInfo->GetWidth()) * 0.5f, *top});
    if (m_info_back)
        m_info_back->SetWndRect(taken);
    return true;
}

void CUIActorMenu::InfoCurItem(CUICellItem* cell_item)
{
    if (!m_ItemInfo)
        return;
    const ui::Inventory& inventory = ui::inventory();
    const SAsked asked{.item = cell_item ? cell_item->id() : ui::ItemView::NoObject, .at = inventory.Changed(),
        .pristine = inventory_hotkeys::holding("pristine", HotkeyWindow())};
    if (asked.item == ui::ItemView::NoObject)
    {
        m_info_asked = {};
        if (m_ItemInfo->IsShown())
        {
            m_ItemInfo->Hide();
            if (m_info_back)
                m_info_back->Show(false);
            Stale();
        }
        return;
    }

    if (asked != m_info_asked || m_ItemInfo->shown() != asked.item)
    {
        m_info_asked = asked;
        const u16 worn = inventory.worn_like(asked.item).value_or(ui::ItemView::NoObject);
        const xr_vector<u16> stack = stack_of(*cell_item);
        u32 price = u32(-1);
        pcstr refusal = nullptr;
        if (m_currMenuMode == mmTrade)
        {
            const std::optional<u32> asked_price = inventory.stack_price(stack);
            price = asked_price.value_or(u32(-1));
            if (!asked_price && cell_item->view().refusal.size())
                refusal = cell_item->view().refusal.c_str();
        }
        m_ItemInfo->SetPristine(asked.pristine);
        m_ItemInfo->Show(asked.item, worn, price, refusal, stack);
        Stale();
    }

    const bool placed = PlaceInfo();
    if (m_info_back)
        m_info_back->Show(placed && m_info_places[m_currMenuMode].tops.size() > 1);
    if (placed)
        return;
    const float left = GetWndRect().lt.x;
    fit_in_rect(m_ItemInfo, Frect().set(0.0f, 0.0f, UI_BASE_WIDTH - left, UI_BASE_HEIGHT),
        g_bag_window_look->card_edge, left);
}

// -------------------------------------------------------------------------------------------------
// What goes with the thing under the cursor

template <typename F>
void CUIActorMenu::for_each_armament_list(F&& f) const
{
    const auto visit = [&](CUIDragDropListEx* list)
    {
        if (list)
            f(list);
    };
    EachPlace([&](const eActorMenuListType id) { visit(m_pLists[id]); });
    visit(m_pQuickSlot);
    switch (m_currMenuMode)
    {
    case mmTrade:
        for (const auto id : {eTradeActorBagList, eTradeActorList, eTradePartnerBagList, eTradePartnerList})
            visit(m_pLists[id]);
        break;
    case mmDeadBodySearch:
        visit(m_pLists[eSearchLootBagList]);
        visit(m_pLists[eSearchLootActorBagList]);
        break;
    default: visit(m_pLists[eInventoryBagList]); break;
    }
}

void CUIActorMenu::clear_highlight_lists()
{
    for_each_armament_list(
        [](CUIDragDropListEx* list)
        {
            list->Highlight(false);
            list->clear_select_armament();
        });
    m_highlight_clear = true;
}

void CUIActorMenu::set_highlight_item(CUICellItem* cell_item)
{
    if (cell_item->id() == ui::ItemView::NoObject)
        return;

    const ui::RelatedView related = ui::inventory().related(cell_item->id());
    // While a thing is carried its places are lit by the lists themselves.
    if (!CUIDragDropListEx::m_drag_item)
    {
        const EDDListType from = GetListType(cell_item->OwnerList());
        for (const u16 slot : related.slots)
        {
            CUIDragDropListEx* const list = GetSlotList(slot);
            if (GetListType(list) == iActorSlot)
                list->Highlight(true);
        }
        if (related.belt && from != iActorBelt && m_pLists[eInventoryBeltList])
            m_pLists[eInventoryBeltList]->Highlight(true);
        if (related.quick && from != iQuickSlot && m_pQuickSlot)
            m_pQuickSlot->Highlight(true);
    }
    for_each_armament_list(
        [&related](CUIDragDropListEx* list)
        {
            for (u32 i = 0; i < list->ItemsCount(); ++i)
            {
                CUICellItem* const cell = list->GetItemIdx(i);
                cell->m_select_armament = std::ranges::contains(related.items, cell->id());
            }
        });
    m_highlight_clear = false;
}

void CUIActorMenu::HighlightInSlot(
    EDDListType type, u16 /*slot_id*/, const std::function<bool(const ui::ItemView&)>& wanted)
{
    CUIDragDropListEx* list = GetListByType(type);
    if (!list)
        list = m_pLists[eInventoryBagList];
    if (!list)
        return;

    for (u32 i = 0; i < list->ItemsCount(); ++i)
    {
        CUICellItem* const cell = list->GetItemIdx(i);
        if (cell->id() != ui::ItemView::NoObject && wanted(cell->view()))
            cell->m_select_armament = true;
    }
    m_highlight_clear = false;
}

// -------------------------------------------------------------------------------------------------
// The menu of a thing

bool CUIActorMenu::HasActs()
{
    CUICellItem* const cell = CellUnderCursor();
    const ui::Inventory& inventory = ui::inventory();
    const SAsked asked{.item = cell ? cell->id() : ui::ItemView::NoObject, .at = inventory.Changed()};
    if (asked != m_acts_asked)
    {
        m_acts_asked = asked;
        m_has_acts = asked.item != ui::ItemView::NoObject && !inventory.acts(stack_of(*cell)).empty();
    }
    return m_has_acts;
}

void CUIActorMenu::ActivatePropertiesBox()
{
    TryHidePropertiesBox();
    if (m_currMenuMode == mmUndefined || CurrentId() == ui::ItemView::NoObject)
        return;

    m_acts = ui::inventory().acts(stack_of(*m_pCurrentCellItem));
    if (m_acts.empty())
        return;
    m_UIPropertiesBox->RemoveAll();
    for (size_t i = 0; i < m_acts.size(); ++i)
        m_UIPropertiesBox->AddItem(m_acts[i].words.c_str(), reinterpret_cast<void*>(i), u32(m_acts[i].act));
    m_UIPropertiesBox->AutoUpdateSize();

    Frect window;
    GetAbsoluteRect(window);
    const Fvector2 cursor = GetUICursor().GetCursorPosition();
    m_UIPropertiesBox->Show(window, {cursor.x - window.lt.x, cursor.y - window.lt.y});
    PlaySnd(eProperties);
}

void CUIActorMenu::TryHidePropertiesBox()
{
    if (m_UIPropertiesBox->IsShown())
        m_UIPropertiesBox->Hide();
}

void CUIActorMenu::ProcessPropertiesBoxClicked(CUIWindow*, void*)
{
    CUIListBoxItem* const row = m_UIPropertiesBox->GetClickedItem();
    const size_t index = row ? reinterpret_cast<size_t>(row->GetData()) : m_acts.size();
    if (index >= m_acts.size() || CurrentId() == ui::ItemView::NoObject)
        return;

    const ui::ItemAct act = m_acts[index];
    if (act.act == INVENTORY_OPEN_ACTION)
    {
        OpenContainer(CurrentId());
        return;
    }
    if (act.act == INVENTORY_REPAIR)
    {
        TryRepairItem(this, nullptr);
        return;
    }
    const xr_vector<u16> stack = stack_of(*m_pCurrentCellItem);
    const pcstr refusal = ui::inventory().act(stack, act);
    SetCurrentItem(nullptr);
    Refused(refusal);
}

// -------------------------------------------------------------------------------------------------
// The whole of a side

void CUIActorMenu::TakeAllFromPartner()
{
    if (!m_pLists[eSearchLootBagList])
        return;
    // Under a filter only what it shows.
    xr_vector<u16> things;
    for (const CUICellItem* cell : m_pLists[eSearchLootBagList]->GetShownItems())
        add_stack(things, *cell);
    if (things.empty())
        return;
    SetCurrentItem(nullptr);
    m_focus_next = things;
    Refused(ui::inventory().take_all(things));
}

void CUIActorMenu::StoreAllToPartner()
{
    CUIDragDropListEx* const bag = GetListByType(iActorBag);
    if (!bag)
        return;
    xr_vector<u16> things;
    for (const CUICellItem* cell : bag->GetShownItems())
    {
        if (!cell->view().quest)
            add_stack(things, *cell);
    }
    if (things.empty())
        return;
    SetCurrentItem(nullptr);
    Refused(ui::inventory().store_all(things));
}

void CUIActorMenu::Refused(pcstr words)
{
    if (words && words[0])
        CallMessageBoxOK(words);
}

void CUIActorMenu::CallMessageBoxOK(pcstr text)
{
    if (!m_message_box_ok)
        return;
    m_message_box_ok->SetText(text);
    m_message_box_ok->ShowDialog(false);
}
