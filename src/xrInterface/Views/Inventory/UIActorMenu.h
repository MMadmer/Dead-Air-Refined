#pragma once

#include "xrInterface/Model/Inventory.h"
#include "xrInterface/Model/InventoryTools.h"
#include "xrInterface/Stage/UIDialogWnd.h"
#include "xrInterface/Views/Inventory/UIActorMenuHotkeys.h"
#include "xrInterface/Views/Inventory/UIActorMenuTools.h"
#include "xrInterface/Views/Items/UICellItem.h"
#include "xrSound/Sound.h"
#include "xrUICore/Callbacks/UIWndCallback.h"
#include "xrUICore/Hint/UIHint.h"
#include "xrUICore/UIMessages.h"

#include <functional>
#include <memory>

class CActorMenuBag;
class CActorMenuBargain;
class CActorMenuOutfit;
class CActorMenuSearch;
class CUIDragDropListEx;
class CUIDragDropReferenceList;
class CUIDragItem;
class CUI3tButton;
class CUIContainerWnd;
class CUIInventoryHotkeysPanel;
class CUIInventoryToolbar;
class CUIInventoryUpgradeWnd;
class CUIItemCompare;
class CUIItemInfo;
class CUIMessageBoxEx;
class CUIPropertiesBox;
class CUIStatic;
class CUIWindow;
class CUIXml;
struct SInventoryHotkey;
enum class EHotkeyTrigger : u8;

// The window of things: the inventory, the trade, the search of a body or a box, the bench of a technician. It shows
// ui::inventory() and asks it for everything it does. Its widgets belong to its parts (UIActorMenuBag.h, the others),
// but the grids are its own: a thing goes from any of them to any other.
class CUIActorMenu final : public CUIDialogWnd, public CUIWndCallback
{
    using inherited = CUIDialogWnd;

    friend class CActorMenuBag;
    friend class CActorMenuBargain;
    friend class CActorMenuOutfit;
    friend class CActorMenuSearch;

protected:
    enum eActorMenuSndAction
    {
        eSndOpen = 0,
        eSndClose,
        eItemToSlot,
        eItemToBelt,
        eItemToRuck,
        eProperties,
        eDropItem,
        eAttachAddon,
        eDetachAddon,
        eItemUse,
        eSndMax
    };

    enum eActorMenuListType
    {
        eInventoryKnifeList,
        eInventoryPistolList,
        eInventoryAutomaticList,
        eInventorySidearmList,
        eInventoryBinocularList,
        eInventoryGrenadeList,

        eInventoryBackpackList,
        eInventoryOutfitList,
        eInventoryHelmetList,

        eInventoryBeltList,
        eInventoryDetectorList,

        eInventoryBagList,

        eTradeActorList,
        eTradeActorBagList,

        eTradePartnerList,
        eTradePartnerBagList,

        eSearchLootBagList,
        eSearchLootActorBagList,

        eTrashList,

        // The places of modules, in the order of ui::Inventory::extra_places.
        eExtraList,
        eListCount = eExtraList + 16
    };
    // What is worn: the lists of the window itself, and those of modules.
    template <typename Look>
    static void EachPlace(Look&& look)
    {
        for (int id = eInventoryKnifeList; id <= eInventoryDetectorList; ++id)
            look(eActorMenuListType(id));
        for (int id = eExtraList; id < eListCount; ++id)
            look(eActorMenuListType(id));
    }

    EMenuMode m_currMenuMode{mmUndefined};
    u16 m_actor{ui::PersonView::Nobody}, m_partner{ui::PersonView::Nobody}, m_box{ui::PersonView::Nobody};

    ref_sound sounds[eSndMax];
    u32 m_sound_at[eSndMax]{}; // Device.dwTimeContinual
    void PlaySnd(eActorMenuSndAction a);

    // The parts, and what they show of the model.
    std::unique_ptr<CActorMenuBag> m_bag;
    std::unique_ptr<CActorMenuOutfit> m_outfit;
    std::unique_ptr<CActorMenuBargain> m_bargain;
    std::unique_ptr<CActorMenuSearch> m_search;
    ui::Binder m_shown;
    u32 m_session{}; // ui::Inventory::session the lists are of
    u32 m_deeds{}; // the last one heard

    CUICellItemRef m_pCurrentCellItem;

    // Messages
    CUIPropertiesBox* m_UIPropertiesBox{};
    xr_vector<ui::ItemAct> m_acts; // the rows of the menu of a thing
    CUIMessageBoxEx* m_message_box_ok{};

    // The bench of a technician (UIActorMenuUpgrade.cpp)
    CUIInventoryUpgradeWnd* m_pUpgradeWnd{};
    CUICellItemRef m_upgrade_selected;

    CUIStatic* m_LeftBackground{}; // of the side of the other one
    // The steel between the panes and what stands in them: of the window, over the other side, of the things before a
    // technician. Without the last one the bench stands beside the window as it is.
    CUIWindow *m_frame{}, *m_other_frame{}, *m_bench_frame{};
    // Where the strip of hints lies with one side in the window and with both.
    Frect m_strip_narrow{}, m_strip_wide{};
    std::unique_ptr<CUIStatic> m_trash_sign; // by a thing in the hand that would be thrown away
    CUIItemInfo* m_ItemInfo{};
    // Where the card of a thing chosen with a gamepad stands, by the mode of the window: the lowest of the `tops` it fits
    // under.
    struct SInfoPlace
    {
        Frect room{};
        xr_vector<float> tops;
    };
    std::array<SInfoPlace, mmDeadBodySearch + 1> m_info_places;
    CUIStatic* m_info_back{}; // under a card that stands over other panes, down to the bottom of its room
    void InitInfoPlaces(CUIXml& xml);
    bool PlaceInfo();
    CUI3tButton* m_exit_button{};
    UIHint* m_hint_wnd{};

    // Drag&Drop lists
    CUIDragDropListEx* m_pLists[eListCount]{};

    // Whether a list takes what is in the hand: the delegate does not say which one asks.
    struct SGate
    {
        CUIActorMenu* menu{};
        CUIDragDropListEx* list{};
        bool MayTake(CUICellItem* cell) { return menu->MayTake(cell, list); }
    };
    SGate m_gates[eListCount + 1]; // the last one: of the quick slots

public:
    // The last of the keys of a button is the gamepad's: a layout gives the first ones.
    static constexpr size_t PadKey = 3;

    CUIDragDropReferenceList* m_pQuickSlot{};

protected:
    // Sort and filter rows over the item grids
    xr_vector<CUIInventoryToolbar*> m_inventory_tools;
    EItemCategory m_item_filter{ EItemCategory::All };
    // the pane whose row the bumpers of the gamepad turn: the one the focus was in last
    EInventoryPane m_turned_pane{ EInventoryPane::Actor };
    // ui::InventoryTools::settled as the grids were last laid out for
    u32 m_tools_settled{};

    // The hotkeys of the item grids, their panel, the comparison (UIActorMenuHotkeys.cpp)
    CUIInventoryHotkeysPanel* m_hotkeys_panel{};
    std::unique_ptr<CUIItemCompare> m_compare_wnd; // a window of its own over this one
    std::unique_ptr<CUIContainerWnd> m_container_wnd; // another one
    // A hover hotkey fires again only once the cursor has moved: the grid closing up under a still
    // cursor would carry off the next item as well.
    Fvector2 m_hover_cursor{ -1.0f, -1.0f };
    // the release of a press a hotkey took goes nowhere
    EUIMessages m_swallow_up{};
    bool m_swallow_armed{};
    u32 m_card_read_at{}; // when the stick was last over the card of a thing
    // A hover hotkey acts after the update: the cell it moves is one the grid is walking through.
    struct SPendingHover
    {
        shared_str action;
        u16 item{ u16(-1) };
    } m_pending_hover;
    // the item a hover hotkey could not move, left alone until the cursor is over another
    u16 m_hover_refused{ u16(-1) };
    // items picked for a comparison; the first one's kind is the only one the others may be
    xr_vector<u16> m_picks;
    u8 m_pick_kind{};
    u32 m_picks_checked{}; // ui::Inventory::Changed as the picks were last looked for in it

    bool m_item_info_view{};
    bool m_highlight_clear{true};
    // What the hint was filled for and what was asked for its menu: asked again when anything changes.
    struct SAsked
    {
        u16 item{ui::ItemView::NoObject};
        u32 at{}; // ui::Inventory::Changed
        bool pristine{};
        bool operator==(const SAsked&) const = default;
    } m_info_asked, m_acts_asked;
    bool m_has_acts{};
    // The hint of a control is on the screen. The hints are no children of the window: the cursor goes through them.
    bool m_hint_drawn{};
    // The focus of the gamepad is on the other side of a trade or a search.
    bool m_other_side{};
    // Where the focus stood on each side when it was left.
    struct SStood
    {
        CUIDragDropListEx* list{};
        Fvector2 at{};
    };
    SStood m_stood[2];
    // What the gamepad stands on once the lists are shown: the first of these that is here.
    xr_vector<u16> m_focus_next;

public:
    void SetMenuMode(EMenuMode mode);
    EMenuMode GetMenuMode() const { return m_currMenuMode; }
    // By the numbers of the objects; ui::PersonView::Nobody: none.
    void SetActor(u16 id);
    void SetPartner(u16 id);
    [[nodiscard]] u16 GetPartner() const { return m_partner; }
    void SetInvBox(u16 id);
    [[nodiscard]] u16 GetInvBox() const { return m_box; }
    // The things lie as the layout wants them before a technician.
    [[nodiscard]] bool AtBench() const { return m_currMenuMode == mmUpgrade && m_bench_frame; }
    // Whose things are looked through: a body's or a box's.
    [[nodiscard]] u16 Searched() const;
    // dar_ui_open trade: the partner may stand anywhere until the menu closes
    void SetDistanceExempt(bool exempt) const { ui::inventory().anywhere(exempt); }

private:
    void clear_highlight_lists();
    // Every list of the mode a thing may be in: the player's slots, belt and quick slots, and the bags.
    template <typename F>
    void for_each_armament_list(F&& f) const;
    void set_highlight_item(CUICellItem* cell_item);

protected:
    void Construct();
    void InitTrashSign(CUIXml& uiXml);
    void InitSounds(CUIXml& uiXml);
    void InitInput();

    void InitInventoryTools();
    void InitHotkeys(CUIXml& uiXml);

    void SyncInventoryTools();
    void ResetInventoryTools();
    void OnInventoryToolClicked(CUIWindow* w, void* d);
    // the order every grid is laid out in (ui_inv_sort), applied to the grids on screen at once
    void SetSortMode(EInventorySort mode);
    // true when a drop-down of orders was open
    bool CloseSortModes();
    bool CellPassesItemFilter(CUICellItem* itm);
    // the next filter of the row, round the end
    void StepItemFilter(int way);
    // what the bumpers of the gamepad turn in the window as it is now
    void TurnPages(int way);
    // the pane a grid shows, false for a slot, the belt, a trade table
    bool PaneOfList(CUIDragDropListEx* list, EInventoryPane& pane);
    // the pane the focus of the gamepad is in, none while it is elsewhere
    bool FocusedPane(EInventoryPane& pane);
    bool OfOtherSide(CUIDragDropListEx* list);

    // hotkeys
    u8 HotkeyWindow() const;
    void SyncHotkeys();
    CUICellItem* CellUnderCursor();
    bool OverHotkeysPanel() const;
    bool TryHotkey(EHotkeyTrigger trigger, int key = 0);
    bool TryHoverHotkey(CUICellItem* itm);
    void RunPendingHover();
    // the cell of a grid holding this item, itself or grouped under it
    CUICellItem* CellOfItem(u16 id);
    // a window over the grids takes the mouse: the comparison, a drop-down of orders
    bool GridsCovered() const;
    // a hotkey's action, an action button's: the window's own, or one for the item of `cell`
    bool RunWindowAction(const shared_str& action, CUICellItem* cell);
    void OnHotkeysPanelClose(CUIWindow*, void*);
    // the first `count` items of a cell to where a double click would send them
    bool SendItems(CUICellItem* cell, u32 count);
    bool MoveCell(CUICellItem* cell, bool whole_stack);
    bool SplitCell(CUICellItem* cell);
    bool DropCell(CUICellItem* cell, bool whole_stack);
    // the comparison
    void TogglePick(CUICellItem* cell);
    void ClearPicks();
    bool IsPicked(CUICellItem* cell) const;
    u8 CellPickState(CUICellItem* cell);
    void PrunePicks();
    // the picks changed: the marks over the icons of every grid are drawn anew
    void ShowPicks();
    void OpenCompare();
    void UpdatePendingSort();
    // lays the pane out anew in the current order
    void RefillInventoryPane(EInventoryPane pane);
    CUIDragDropListEx* GetInventoryPaneList(EInventoryPane pane);

    // The things of a pane as its grid shows them: without those that leave, with the worn ones the layout has no place
    // for.
    [[nodiscard]] xr_vector<ui::ItemView> PaneItems(EInventoryPane pane);
    void ShowPane(EInventoryPane pane);
    // The model is asked and what changed in it is shown.
    void ShowThings();
    void ClearLists();
    // What the mode has of the window.
    void ShowParts();
    void PlayDeeds();

    // A grid of the layout with what stands by it: the scale of the wear, the light over a place the thing goes to, the
    // cover of a closed one. None: the layout has no such grid.
    CUIDragDropListEx* CreateList(CUIXml& xml, eActorMenuListType id, pcstr node, bool required, pcstr wear = nullptr,
        pcstr light = nullptr, pcstr cover = nullptr);
    void BindDragDropListEvents(CUIDragDropListEx* lst, SGate& gate);
    void RegisterCallback(CUIWindow* window, s16 event, const CUIWndCallback::void_function& callback);

    static bool ShowIfExist(CUIWindow* window, bool status);

    EDDListType GetListType(CUIDragDropListEx* l);

public:
    CUIDragDropListEx* GetListByType(EDDListType t);
    // Whether a thing may be dragged from the one to the other at all, whatever it is.
    static bool AllowItemDrops(EDDListType from, EDDListType to);

protected:
    // The grid of a place on the player, the bag for a place without one.
    CUIDragDropListEx* GetSlotList(u16 slot_idx);
    // The place on the player a list stands for.
    bool SlotOfList(const CUIDragDropListEx* list, u16& slot) const;

    bool MayTake(CUICellItem* cell, CUIDragDropListEx* list);

    bool OnItemDrop(CUICellItem* itm);
    // The thing a dropped one lies on: the only one of the new list, else the one under the cursor.
    u16 DroppedOnto(CUIDragDropListEx* old_owner, CUIDragDropListEx* new_owner);
    static u16 ThingUnderHand(CUIDragDropListEx& list);
    bool OnItemStartDrag(CUICellItem* itm);
    bool OnItemDbClick(CUICellItem* itm);
    bool OnItemSelected(CUICellItem* itm);
    bool OnItemRButtonClick(CUICellItem* itm);
    bool OnItemFocusReceive(CUICellItem* itm);
    bool OnItemFocusLost(CUICellItem* itm);
    bool OnItemFocusedUpdate(CUICellItem* itm);
    void OnDragItemOnTrash(CUIDragItem* item, bool b_receive);

    void InitUpgradeMode();
    void DeInitUpgradeMode();

public:
    void SetCurrentItem(CUICellItem* itm);
    CUICellItem* CurrentItem() { return m_pCurrentCellItem; }
    // ItemView::NoObject: none.
    [[nodiscard]] u16 CurrentId() const;

protected:
    void InfoCurItem(CUICellItem* cell_item);

    // The menu of a thing.
    [[nodiscard]] bool HasActs();
    void ActivatePropertiesBox();
    void TryHidePropertiesBox();
    void ProcessPropertiesBoxClicked(CUIWindow* w, void* d);

    void SetupUpgradeItem();
    void UpdateUpgradeItem();
    void StepUpgradeItem(int way);
    void TrySetCurUpgrade();
    void TryRepairItem(CUIWindow* w, void* d);

    // The other button of the gamepad and the key of the sprint: the whole deal, everything there is, the upgrade.
    void OnPressUserKey(bool take);
    // The rows of the buttons for the mode and for the side the focus is on.
    void SyncInput();
    void UpdateFocus();
    void OnBtnTakeAll(CUIWindow*, void*) { TakeAllFromPartner(); }
    // The list the focus of the gamepad is in.
    CUIDragDropListEx* FocusedList() const;
    bool FocusOn(CUIDragDropListEx* list);
    // The gamepad goes over to the other side of the window, and back to where it stood there. One side is the bag, the
    // other is the other one's things, or what is worn where there is nobody.
    void StepPane();
    [[nodiscard]] bool MayStepPane() const;
    [[nodiscard]] bool OnSide(size_t side, const std::function<bool(CUIDragDropListEx*)>& fits) const;
    [[nodiscard]] size_t OtherSide() const;
    // A refusal with something to say.
    void Refused(pcstr words);

public:
    CUIActorMenu();
    ~CUIActorMenu() override;

    bool StopAnyMove() override { return m_currMenuMode != mmInventory; }
    bool NeedCenterCursor() const override;
    CUIWindow* PadEntry() override;
    void SendMessage(CUIWindow* pWnd, s16 msg, void* pData = nullptr) override;
    void Draw() override;
    void Update() override;
    using inherited::Show;
    void Show(bool status) override;

    bool OnKeyboardAction(int dik, EUIMessages keyboard_action) override;
    bool OnMouseAction(float x, float y, EUIMessages mouse_action) override;
    bool ScrollAt(const Fvector2& at, float by) override;

    void CallMessageBoxOK(pcstr text);

    // The number of the thing on the bench.
    [[nodiscard]] u16 get_upgrade_item() const;

    void OnBtnExitClicked(CUIWindow* w, void* d) { HideDialog(); }
    void TakeAllFromPartner();
    void StoreAllToPartner();

    UIHint* get_hint_wnd() { return m_hint_wnd; }

    // the panel of hotkeys (ui_inv_hotkeys keeps whether it is up)
    void ShowHotkeysPanel(bool show);
    bool HotkeysPanelShown() const;
    // the console's and the scripts' way to the hotkeys and the comparison
    bool RunHotkeyAction(pcstr action);
    // an item in or out of the comparison; false when its kind is not the picked one's or it is full
    bool PickItem(u16 id);
    u32 PickedCount() const { return u32(m_picks.size()); }
    void ClearComparison() { ClearPicks(); }
    void OpenComparison() { OpenCompare(); }
    // the window of a container the player has
    void OpenContainer(u16 id);
    // the centre of the first cell on screen holding an item of `section` (dar_ui_cursor_item)
    bool FindCellCenter(pcstr section, Fvector2& at);

    // The sort and filter row: what its buttons do, open to scripts as well.
    bool SortInventoryPane(EInventoryPane pane);
    void SetItemFilter(EItemCategory category);
    EItemCategory GetItemFilter() const { return m_item_filter; }

    // The scripts light the things they look for, until another thing is looked at.
    void HighlightInSlot(EDDListType type, u16 slot_id, const std::function<bool(const ui::ItemView&)>& wanted);

    pcstr GetDebugType() override { return "CUIActorMenu"; }

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CUIDialogWnd);
}; // class CUIActorMenu
