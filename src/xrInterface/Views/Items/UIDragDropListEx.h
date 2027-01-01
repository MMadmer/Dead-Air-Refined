#pragma once

#include "xrInterface/Model/Items.h"
#include "xrUICore/Callbacks/UIWndCallback.h"
#include "xrUICore/Static/UIShapeStyle.h"
#include "xrUICore/UIMessages.h"
#include "xrUICore/Windows/UIWindow.h"
#include "xrUICore/ui_defs.h"

#include <span>

class CUIProgressBar;

class CUICellContainer;
class CUIScrollBar;
class CUIStatic;
class CUICellItem;
class CUIDragItem;

// inv_highlight_equipped: what is worn is marked in the bag
extern int g_inv_highlight_equipped;

struct CUICell
{
    CUICellItem* m_item{};
    bool m_bMainItem{};

    void SetItem(CUICellItem* itm, bool bMain)
    {
        VERIFY(itm);
        m_item = itm;
        m_bMainItem = bMain;
    }
    bool Empty() const { return !m_item; }
    bool MainItem() const { return m_bMainItem; }
    void Clear();
    bool operator==(const CUICell& C) const { return m_item == C.m_item; }
};

// The cells of a grid drawn by the xms_ui_shape shader (the layout's <cells> node): an empty cell,
// the plate under an item, the item selected, marked (equipped, the quick slot's own), related (the
// ammunition and addons of the selected weapon), blocked (what a trade or a script refuses), and the
// area a dragged item would take. A grid without them keeps its ui_grid texture.
// Picked and dim are drawn over the icons of any grid, textured or not: an item picked for a
// comparison, and the items that cannot join it.
struct SUIGridLooks
{
    enum Look : u8
    {
        Empty,
        Item,
        Selected,
        Marked,
        Related,
        Blocked,
        Drop,
        Picked,
        Dim,
        Count
    };
    SUIShapeStyle looks[Count];

    // the overlays of a grid without <cells>: the theme's cell_picked and cell_dim
    static const SUIGridLooks& Overlays();
};

// Cells from the left top one, `size` of them across and down; none: no size.
struct SCellArea
{
    int x{}, y{}, columns{}, rows{};

    [[nodiscard]] bool Empty() const { return columns <= 0 || rows <= 0; }
    [[nodiscard]] bool Has(int cx, int cy) const { return cx >= x && cy >= y && cx < x + columns && cy < y + rows; }
    bool operator==(const SCellArea&) const = default;
};

using UI_CELLS_VEC = xr_vector<CUICell>;
using UI_CELLS_VEC_IT = UI_CELLS_VEC::iterator;

class CUIDragDropListEx : public CUIWindow, public CUIWndCallback
{
    friend class CUICellContainer;
    using inherited = CUIWindow;

    enum
    {
        flGroupSimilar = (1 << 0),
        flAutoGrow = (1 << 1),
        flCustomPlacement = (1 << 2),
        flVerticalPlacement = (1 << 3),
        flAlwaysShowScroll = (1 << 4),
        flVirtualCells = (1 << 5),
    };
    Flags8 m_flags;
    Ivector2 m_orig_cell_capacity{};
    Ivector2 m_max_cell_capacity{};
    Ivector2 m_virtual_cells_alignment{};
    Fvector2 m_blocker_spacing{};
    Fvector2 m_highlighter_spacing{};
    bool m_bConditionProgBarVisible{};
    bool m_highlighted{};

protected:
    CUICellItem* m_selected_item{};
    CUICellContainer* m_container;
    CUIScrollBar* m_vScrollBar;
    CUIStatic* m_highlighter{};
    void SpaceHighlighter(const Fvector2& spacing) { m_highlighter_spacing = spacing; }
    CUIStatic* m_blocker{};
    CUIProgressBar* m_condition_indicator{};
    float m_indicator_width{};

    // The cells the thing would take, put with its left top one there; none: there is no room.
    virtual SCellArea AreaFor(CUICellItem& cell, const Ivector2& at);
    void Place(CUICellItem* itm, const Ivector2& cell_pos);

    virtual void OnScrollV(CUIWindow* w, void* pData);
    virtual void OnItemStartDragging(CUIWindow* w, void* pData);
    virtual void OnItemDrop(CUIWindow* w, void* pData);
    virtual void OnItemSelected(CUIWindow* w, void* pData);
    virtual void OnItemLButtonClick(CUIWindow* w, void* pData);
    virtual void OnItemRButtonClick(CUIWindow* w, void* pData);
    virtual void OnItemDBClick(CUIWindow* w, void* pData);
    virtual void OnItemFocusReceived(CUIWindow* w, void* pData);
    virtual void OnItemFocusLost(CUIWindow* w, void* pData);
    virtual void OnItemFocusedUpdate(CUIWindow* w, void* pData);

public:
    static CUIDragItem* m_drag_item;
    CUIDragDropListEx();
    ~CUIDragDropListEx() override;
    void InitDragDropList(Fvector2 pos, Fvector2 size);

    using DRAG_CELL_EVENT = Delegate<bool(CUICellItem*)>;
    using DRAG_ITEM_EVENT = Delegate<void(CUIDragItem*, bool)>;
    using CELL_FILTER = Delegate<bool(CUICellItem*)>;
    // what lies over a cell's icon: ECellState bits
    using CELL_STATE = Delegate<u8(CUICellItem*)>;
    enum ECellState : u8
    {
        cellPicked = 1 << 0,
        cellDimmed = 1 << 1,
        cellRefused = 1 << 2, // whoever deals with the player does not take it
    };

    DRAG_CELL_EVENT m_f_item_drop;
    DRAG_CELL_EVENT m_f_item_start_drag;
    DRAG_CELL_EVENT m_f_item_db_click;
    DRAG_CELL_EVENT m_f_item_selected;
    DRAG_CELL_EVENT m_f_item_lbutton_click;
    DRAG_CELL_EVENT m_f_item_rbutton_click;
    DRAG_CELL_EVENT m_f_item_focus_received;
    DRAG_CELL_EVENT m_f_item_focus_lost;
    DRAG_CELL_EVENT m_f_item_focused_update;
    DRAG_ITEM_EVENT m_f_drag_event;
    // Whether the thing in the hand may be put here: a gamepad steps only to such lists, and only they light the place
    // under it. Without it every list may take it.
    DRAG_CELL_EVENT m_f_may_take;

    u32 back_color{0xFFFFFFFF};

    const Ivector2& CellsCapacity();
    // What lies in the list is laid out anew when it does not fit as it lies.
    void SetCellsCapacity(const Ivector2 c);
    void SetStartCellsCapacity(const Ivector2 c)
    {
        m_orig_cell_capacity = c;
        SetCellsCapacity(c);
    }
    void ResetCellsCapacity()
    {
        VERIFY(ItemsCount() == 0);
        SetCellsCapacity(m_orig_cell_capacity);
    }

    void SetMaxCellsCapacity(const Ivector2& c);
    const Ivector2& MaxCellsCapacity() const { return m_max_cell_capacity; }

    const Ivector2& CellSize();
    void SetCellSize(const Ivector2 new_sz);
    const Ivector2& CellsSpacing();
    void SetCellsSpacing(const Ivector2& new_sz);
    void SetCellsVertAlignment(xr_string alignment);
    void SetCellsHorizAlignment(xr_string alignment);

    const Ivector2 GetVirtualCellsAlignment() { return m_virtual_cells_alignment; }
    int ScrollPos();
    // The scroll bar for what lies here now, from the top.
    void ReinitScroll();
    void GetClientArea(Frect& r);
    // Of the thing in the hand: the middle of its left top cell, which picks the cell it is nearest to.
    Fvector2 GetDragItemPosition();

    void SetAutoGrow(bool b);
    bool IsAutoGrow();
    void SetGrouping(bool b);
    bool IsGrouping();
    void SetCustomPlacement(bool b);
    bool GetCustomPlacement();
    void SetVerticalPlacement(bool b);
    bool GetVerticalPlacement();
    void SetAlwaysShowScroll(bool b);
    bool GetVirtualCells();
    void SetVirtualCells(bool b);

    void SetHighlighter(CUIStatic* highlighter, Fvector2 spacing, bool convertPosToOurs = true);
    CUIStatic* GetHighlighter() const { return m_highlighter; }
    const Fvector2& GetHighlighterSpacing() const { return m_highlighter_spacing; }
    void Highlight(bool highlight);
    [[nodiscard]] bool Highlighted() const { return m_highlighted; }

    void SetBlocker(CUIStatic* blocker, Fvector2 spacing, bool convertPosToOurs = true);
    CUIStatic* GetBlocker() const { return m_blocker; }
    const Fvector2& GetBlockerSpacing() const { return m_blocker_spacing; }

    // The wear of the first thing here, on a scale that stands apart from the cells.
    void SetConditionIndicator(CUIProgressBar* indicator, bool convertPosToOurs = true);
    CUIProgressBar* GetConditionIndicator() const { return m_condition_indicator; }

    // So many cells in the shape of the markup's grid, a line more when they do not come out even.
    Ivector2 CalculateCapacity(int desiredCells);

    bool GetConditionProgBarVisibility() { return m_bConditionProgBarVisible; }
    void SetConditionProgBarVisibility(bool b) { m_bConditionProgBarVisible = b; }

    void SetGridLooks(std::unique_ptr<SUIGridLooks> looks);
    const SUIGridLooks* GetGridLooks() const { return m_grid_looks.get(); }
    // the scroll_bar.xml (or scroll_bar_<name>.xml) profile of the grid's scroll bar
    void SetScrollProfile(pcstr profile) { m_scroll_profile = profile; }

private:
    std::unique_ptr<SUIGridLooks> m_grid_looks;
    shared_str m_scroll_profile{"default"};

public:
    using inherited::Show;
    // Makes the list equal to these things, each its own number. The cells that stay keep their place, their selection
    // and the scroll; the gone go, the new come where they are expected, onto their like or into the first free cell,
    // in the order given.
    void Show(std::span<const ui::ItemView> things);
    void Show(const ui::List<ui::ItemView>& things);
    // The cell the thing lies in, by itself or in its stack; none: it is not here.
    CUICellItem* Find(u16 id);
    // Where the thing is to lie when it comes with one of the next Show.
    void Expect(u16 id, Ivector2 cell);

    // items management
    virtual void SetItem(CUICellItem* itm); // auto
    virtual void SetItem(CUICellItem* itm, Fvector2 abs_pos); // start at cursor pos
    virtual void SetItem(CUICellItem* itm, Ivector2 cell_pos); // start at cell

    u32 ItemsCount();
    CUICellItem* GetItemIdx(u32 idx);
    virtual CUICellItem* RemoveItem(CUICellItem* itm, bool force_root);
    void CreateDragItem(CUICellItem* itm, bool by_pad = false);

    void DestroyDragItem();
    // The thing in the hand goes back where it was taken; a gamepad stands on it again.
    void CancelDrag();
    void ClearAll(bool bDestroy);
    void Compact();
    bool IsOwner(CUICellItem* itm);
    void clear_select_armament();
    Ivector2 PickCell(const Fvector2& abs_pos);
    CUICell& GetCellIdx(size_t idx);
    CUICell& GetCellAt(const Ivector2& pos);
    CUICellContainer* GetContainer() { return m_container; }

    // A visual filter. Rejected cells stay in the list - counted, priced, weighed and removable
    // like any other - but leave the grid, and the accepted ones are packed from the top. An
    // empty filter brings the layout the list had before filtering back as far as it still fits.
    void SetCellFilter(const CELL_FILTER& filter);
    bool HasCellFilter() const { return !m_cell_filter.empty(); }
    void SetCellState(const CELL_STATE& state);
    u8 CellState(CUICellItem* itm) const { return m_cell_state.empty() ? 0 : m_cell_state(itm); }
    // Asks the state of every cell again: called by whoever changed what it answers from.
    void RefreshCellStates();

    // The root cells a bulk move takes: every one, or under a filter only those on screen.
    xr_vector<CUICellItem*> GetShownItems();
    // Takes these root cells out of the list and deletes them with their grouped children.
    void DestroyItems(const xr_vector<CUICellItem*>& cells);

private:
    using LAYOUT = xr_vector<std::pair<CUICellItem*, Ivector2>>;
    static constexpr Ivector2 Nowhere{-1, -1};

    struct SExpected
    {
        u16 id;
        Ivector2 cell;
        u32 till;
    };

    CELL_FILTER m_cell_filter;
    CELL_STATE m_cell_state;
    LAYOUT m_unfiltered_layout;
    xr_vector<SExpected> m_expected;

    // What a gamepad steps over while something is carried; none otherwise.
    CUIWindow* m_places{};
    u32 m_drag_scrolled{};
    static CUIDragDropListEx* s_drag_from;
    static xr_vector<CUIDragDropListEx*> s_lists;

    bool PassesFilter(CUICellItem* itm) const { return m_cell_filter.empty() || m_cell_filter(itm); }
    void ShowThings(const xr_vector<const ui::ItemView*>& things);
    // Forgets it; nowhere: it is not expected.
    Ivector2 TakeExpected(u16 id);
    void PutWhere(CUICellItem* itm, const Ivector2& cell);
    void Adopt(CUICellItem* itm);
    void ParkItem(CUICellItem* itm);
    // Where everything lies now, but for what the filter hides.
    LAYOUT Layout();
    // Puts everything down again: `first` where it is told as far as there is room, the others into the first free
    // cells.
    void Relayout(const LAYOUT& first, const Ivector2& capacity);
    void TrimRows();
    void ContentChanged();
    void ShowIndicator();

    void KeepScroll();
    void ScrollTo(int pos);
    void MoveContents(float to);
    // A window of the layout that has no parent yet, told where it is on the screen (`convert`) or here.
    void TakeOver(CUIWindow& given, bool convert);
    void ReplaceStatic(CUIStatic*& mine, CUIStatic* given, bool convert);

    void CarryBegins(CUICellItem& cell, bool by_pad);
    void CarryEnds();
    void MakePlaces(CUICellItem& cell);
    bool MayTake(CUICellItem& cell) const { return !m_f_may_take || m_f_may_take(&cell); }
    void FollowDrag();
    SCellArea DropArea();

public:
    // UIWindow overriding
    void Update() override;
    bool OnMouseAction(float x, float y, EUIMessages mouse_action) override;
    bool ScrollAt(const Fvector2& at, float by) override;
    void SendMessage(CUIWindow* pWnd, s16 msg, void* pData = nullptr) override;
    [[nodiscard]] bool Scrolls() const override;
    [[nodiscard]] bool HasRows() const override { return true; }
    void Reveal(const CUIWindow& inner) override;

    void OnDragEvent(CUIDragItem* drag_item, bool b_receive);

    pcstr GetDebugType() override { return "CUIDragDropListEx"; }
};

// The grid itself. Only cells are its children.
class CUICellContainer final : public CUIWindow
{
    friend class CUIDragDropListEx;
    friend class CUIDragDropReferenceList;

    using inherited = CUIWindow;

    CUIDragDropListEx* m_pParentDragDropList;
    ui_shader hShader;

    Ivector2 m_cellsCapacity{}; // count      (col, row)
    Ivector2 m_cellSize{}; // pixels (width, height)
    Ivector2 m_cellSpacing{}; // pixels (width, height)
    UI_CELLS_VEC m_cells;
    int m_full_rows{}; // from the top: nothing is free in them

    // The cells the thing in the hand would take.
    UIShown<SCellArea> m_drop{this};

    // Of the drawing that goes on.
    xr_vector<CUICellItem*> m_shown;
    xr_vector<Fvector2> m_shape_centres;

public:
    CUICellContainer(CUIDragDropListEx* parent);

    Ivector2 PickCell(const Fvector2& abs_pos);
    bool ValidCell(const Ivector2& pos) const;
    CUICell& GetCellAt(const Ivector2& pos);

    void Draw() override;

    pcstr GetDebugType() override { return "CUICellContainer"; }

private:
    void ReinitSize();

    SCellArea VisibleCells();
    Frect Span(const SCellArea& cells) const; // absolute
    Frect PlaceOf(const CUICellItem& item) const;
    SUIGridLooks::Look LookOf(CUICellItem& item) const;
    bool Focused(const CUICellItem& item) const;
    void DrawHighlighter(const SCellArea& visible);
    void DrawBlocker();
    // the cells of the ui_grid texture, and those drawn as shapes in its place
    void DrawTexturedCells(const SCellArea& visible);
    void DrawShapeCells(const SCellArea& visible, const SUIGridLooks& looks);
    // The frame of what is under the cursor, picked and dimmed items: over the icons.
    void DrawCellStates(const SUIGridLooks& looks);

    const Ivector2& CellsCapacity() const { return m_cellsCapacity; }
    void SetCellsCapacity(const Ivector2& c);
    const Ivector2& CellSize() const { return m_cellSize; }
    void SetCellSize(const Ivector2& new_sz);
    const Ivector2& CellsSpacing() const { return m_cellSpacing; }
    void SetCellsSpacing(const Ivector2& new_sz);
    Ivector2 Laid(const Ivector2& size) const; // of a thing, as the list lays it
    CUICell& GetCellIdx(size_t idx);
    Ivector2 GetItemPos(CUICellItem* itm);
    bool FindRoom(const Ivector2& size, Ivector2& pos);
    Ivector2 FindFreeCell(const Ivector2& size);
    bool HasFreeSpace(const Ivector2& size);
    // `but`: what lies there does not count.
    bool IsRoomFree(const Ivector2& pos, const Ivector2& size, const CUICellItem* but = nullptr);
    bool RowEmpty(int row) const;

    bool AddSimilar(CUICellItem* itm);
    CUICellItem* FindSimilar(CUICellItem* itm);

    void PlaceItemAtPos(CUICellItem* itm, const Ivector2& cell_pos);
    CUICellItem* RemoveItem(CUICellItem* itm, bool force_root);
    void ClearCells();

    void Grow();
    void ClearAll(bool bDestroy);
    void clear_select_armament();
};
