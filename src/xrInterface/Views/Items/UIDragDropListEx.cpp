#include "pch.hpp"
#include "xrInterface/Views/Items/UIDragDropListEx.h"
#include "xrInterface/Views/Items/UICellItem.h"
#include "xrInterface/Views/Items/UICellItemFactory.h"

#include "Common/object_broker.h"
#include "xrCommon/xr_unordered_map.h"
#include "xrCore/Tuning.h"
#include "xrUICore/Cursor/UICursor.h"
#include "xrUICore/ProgressBar/UIProgressBar.h"
#include "xrUICore/ScrollBar/UIScrollBar.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/Static/UIShapeStyle.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/UIQuads.h"
#include "xrUICore/ui_base.h"
#include "xrUICore/ui_focus.h"

int g_inv_highlight_equipped = 0;

CUIDragItem* CUIDragDropListEx::m_drag_item = nullptr;
CUIDragDropListEx* CUIDragDropListEx::s_drag_from = nullptr;
xr_vector<CUIDragDropListEx*> CUIDragDropListEx::s_lists;

namespace
{
// configs\engine\item_grid.ltx
struct ItemGrid
{
    u32 arrival_patience, edge_scroll_every, pad_places;
    float edge_scroll_zone;
    int cell, scroll_part, wheel_steps;
    float wear_steps, sign_share;
    float tick, tick_margin, tick_inset;
    shared_str cells;

    void Read(const Tuning::Section& in)
    {
        in(arrival_patience, "arrival_patience");
        in(edge_scroll_every, "edge_scroll_every");
        in(pad_places, "pad_places");
        in(edge_scroll_zone, "edge_scroll_zone");
        in(cell, "cell", 1);
        in(scroll_part, "scroll_part", 1);
        in(wheel_steps, "wheel_steps");
        in(wear_steps, "wear_steps", 1.f);
        in(sign_share, "sign_share");
        in(tick, "tick");
        in(tick_margin, "tick_margin");
        in(tick_inset, "tick_inset");
        in(cells, "cells");
    }
};
const Tuning::Table<ItemGrid> g_item_grid{"engine_item_grid"};

// A place a gamepad may put the carried thing in.
class CUICarryPlace final : public CUIWindow
{
public:
    CUICarryPlace(const Frect& rect) : CUIWindow("Place")
    {
        SetAutoDelete(true);
        SetWndRect(rect);
        UI().Focus().RegisterFocusable(this);
    }
    ~CUICarryPlace() override { UI().Focus().UnregisterFocusable(this); }

    pcstr GetDebugType() override { return "CUICarryPlace"; }
};

// A pictogram, not a body: in an empty place it tells what goes there.
bool is_sign(SUIShapeStyle::Kind kind)
{
    return kind != SUIShapeStyle::Kind::Box && kind < SUIShapeStyle::Kind::Void;
}

// A piece of the layout drawn once more, away from its place: the window itself stays where it is.
void draw_moved(CUIWindow& piece, const Fvector2& by)
{
    if (!piece.GetVisible() && !piece.GetCustomDraw())
        return;
    Frect rect;
    piece.GetAbsoluteRect(rect);
    rect.add(by.x, by.y);
    if (const SUIShapeSkin* skin = piece.GetShapeSkin())
        UIShape::Draw(rect, skin->looks[SUIShapeSkin::Normal]);
    else if (auto* picture = smart_cast<CUIStatic*>(&piece); picture && picture->GetShader()->inited())
    {
        CUIStaticItem item = picture->GetUIStaticItem();
        item.SetOwner(nullptr);
        item.SetPos(rect.lt.x, rect.lt.y);
        if (picture->GetStretchTexture())
            item.SetSize({rect.width(), rect.height()});
        item.Render();
    }
    for (CUIWindow* child : piece.GetChildWndList())
        draw_moved(*child, by);
}
} // namespace

void CUICell::Clear()
{
    m_bMainItem = false;
    if (m_item)
        m_item->SetOwnerList(nullptr);
    m_item = nullptr;
}

const SUIGridLooks& SUIGridLooks::Overlays()
{
    static SUIGridLooks looks;
    static u32 built{};
    // the theme is read again whenever the UI is rebuilt
    if (std::exchange(built, UICanvas::Look()) != UICanvas::Look())
    {
        looks = {};
        constexpr std::pair<Look, pcstr> styles[] = {{Picked, "cell_picked"}, {Dim, "cell_dim"}};
        for (const auto& [look, name] : styles)
        {
            if (const SUIShapeSkin* skin = UITheme::Skin(name))
                looks.looks[look] = skin->looks[SUIShapeSkin::Normal];
        }
    }
    return looks;
}

CUIDragDropListEx::CUIDragDropListEx() : CUIWindow(CUIDragDropListEx::GetDebugType())
{
    m_flags.zero();
    m_container = xr_new<CUICellContainer>(this);
    m_vScrollBar = xr_new<CUIScrollBar>();
    m_vScrollBar->SetAutoDelete(true);

    SetCellSize(Ivector2().set(g_item_grid->cell, g_item_grid->cell));

    AttachChild(m_container);
    AttachChild(m_vScrollBar);

    m_vScrollBar->SetWindowName("scroll_v");
    Register(m_vScrollBar);
    AddCallbackStr("scroll_v", SCROLLBAR_VSCROLL, MakeDelegate<&CUIDragDropListEx::OnScrollV>(this));
    AddCallbackStr("cell_item", DRAG_DROP_ITEM_DRAG, MakeDelegate<&CUIDragDropListEx::OnItemStartDragging>(this));
    AddCallbackStr("cell_item", DRAG_DROP_ITEM_DROP, MakeDelegate<&CUIDragDropListEx::OnItemDrop>(this));
    AddCallbackStr("cell_item", DRAG_DROP_ITEM_SELECTED, MakeDelegate<&CUIDragDropListEx::OnItemSelected>(this));
    AddCallbackStr(
        "cell_item", DRAG_DROP_ITEM_LBUTTON_CLICK, MakeDelegate<&CUIDragDropListEx::OnItemLButtonClick>(this));
    AddCallbackStr(
        "cell_item", DRAG_DROP_ITEM_RBUTTON_CLICK, MakeDelegate<&CUIDragDropListEx::OnItemRButtonClick>(this));
    AddCallbackStr("cell_item", DRAG_DROP_ITEM_DB_CLICK, MakeDelegate<&CUIDragDropListEx::OnItemDBClick>(this));
    AddCallbackStr(
        "cell_item", DRAG_DROP_ITEM_FOCUSED_UPDATE, MakeDelegate<&CUIDragDropListEx::OnItemFocusedUpdate>(this));
    AddCallbackStr("cell_item", WINDOW_FOCUS_RECEIVED, MakeDelegate<&CUIDragDropListEx::OnItemFocusReceived>(this));
    AddCallbackStr("cell_item", WINDOW_FOCUS_LOST, MakeDelegate<&CUIDragDropListEx::OnItemFocusLost>(this));

    s_lists.push_back(this);
}

CUIDragDropListEx::~CUIDragDropListEx()
{
    if (m_drag_item && m_drag_item->BackList() == this)
        m_drag_item->SetBackList(nullptr);
    DestroyDragItem();
    std::erase(s_lists, this);

    delete_data(m_container);
}

void CUIDragDropListEx::SetAutoGrow(bool b) { m_flags.set(flAutoGrow, b); }
bool CUIDragDropListEx::IsAutoGrow() { return !!m_flags.test(flAutoGrow); }
void CUIDragDropListEx::SetGrouping(bool b) { m_flags.set(flGroupSimilar, b); }
bool CUIDragDropListEx::IsGrouping() { return !!m_flags.test(flGroupSimilar); }
void CUIDragDropListEx::SetCustomPlacement(bool b) { m_flags.set(flCustomPlacement, b); }
bool CUIDragDropListEx::GetCustomPlacement() { return !!m_flags.test(flCustomPlacement); }
void CUIDragDropListEx::SetVerticalPlacement(bool b) { m_flags.set(flVerticalPlacement, b); }
void CUIDragDropListEx::SetAlwaysShowScroll(bool b) { m_flags.set(flAlwaysShowScroll, b); }
bool CUIDragDropListEx::GetVerticalPlacement() { return !!m_flags.test(flVerticalPlacement); }
void CUIDragDropListEx::SetVirtualCells(bool b) { m_flags.set(flVirtualCells, b); }
bool CUIDragDropListEx::GetVirtualCells() { return !!m_flags.test(flVirtualCells); }

void CUIDragDropListEx::SetGridLooks(std::unique_ptr<SUIGridLooks> looks)
{
    m_grid_looks = std::move(looks);
    m_container->Stale();
}

void CUIDragDropListEx::SendMessage(CUIWindow* pWnd, s16 msg, void* pData)
{
    CUIWndCallback::OnEvent(pWnd, msg, pData);
}

void CUIDragDropListEx::InitDragDropList(Fvector2 pos, Fvector2 size)
{
    inherited::SetWndPos(pos);
    inherited::SetWndSize(size);
    m_vScrollBar->InitScrollBar(Fvector2().set(size.x, 0.0f), size.y, false, m_scroll_profile.c_str());
    m_vScrollBar->SetWndPos(
        Fvector2().set(m_vScrollBar->GetWndPos().x - m_vScrollBar->GetWidth(), m_vScrollBar->GetWndPos().y));
}

void CUIDragDropListEx::TakeOver(CUIWindow& given, bool convert)
{
    if (given.GetParent())
        return;
    given.SetAutoDelete(true);
    AttachChild(&given);
    if (!convert)
        return;
    Fvector2 own;
    GetAbsolutePos(own);
    const Fvector2 at = given.GetWndPos();
    given.SetWndPos({at.x - own.x, at.y - own.y});
}

// The grid draws it in the places of its cells; the window itself is never drawn.
void CUIDragDropListEx::ReplaceStatic(CUIStatic*& mine, CUIStatic* given, bool convert)
{
    if (mine)
    {
        mine->SetCustomDraw(false);
        if (mine->GetParent() == this)
            DetachChild(mine);
    }
    mine = given;
    if (mine)
    {
        mine->SetCustomDraw(true);
        TakeOver(*mine, convert);
    }
    m_container->Stale();
}

void CUIDragDropListEx::SetHighlighter(CUIStatic* highlighter, Fvector2 spacing, bool convertPosToOurs /*= true*/)
{
    ReplaceStatic(m_highlighter, highlighter, convertPosToOurs);
    m_highlighter_spacing = spacing;
}

void CUIDragDropListEx::Highlight(bool highlight)
{
    if (m_highlighted == highlight)
        return;
    m_highlighted = highlight;
    m_container->Stale();
}

void CUIDragDropListEx::SetBlocker(CUIStatic* blocker, Fvector2 spacing, bool convertPosToOurs /*= true*/)
{
    ReplaceStatic(m_blocker, blocker, convertPosToOurs);
    m_blocker_spacing = spacing;
}

void CUIDragDropListEx::SetConditionIndicator(CUIProgressBar* indicator, bool convertPosToOurs /*= true*/)
{
    if (m_condition_indicator && m_condition_indicator->GetParent() == this)
        DetachChild(m_condition_indicator);
    m_condition_indicator = indicator;
    if (!m_condition_indicator)
        return;
    TakeOver(*m_condition_indicator, convertPosToOurs);
    m_indicator_width = m_condition_indicator->GetWidth();
    ShowIndicator();
}

void CUIDragDropListEx::ShowIndicator()
{
    if (!m_condition_indicator)
        return;
    const ui::ItemView* view = ItemsCount() ? &GetItemIdx(0)->view() : nullptr;
    const bool wears = view && view->condition >= 0.f;
    m_condition_indicator->Show(wears);
    if (wears)
        CUICellItem::ShowWear(*m_condition_indicator, *view, m_indicator_width, g_item_grid->wear_steps);
}

Ivector2 CUIDragDropListEx::CalculateCapacity(int desiredCells)
{
    if (desiredCells <= 0)
        return {0, 0};

    const Ivector2& cap = m_orig_cell_capacity;
    if (cap.y > cap.x) // a column, or several
    {
        const int columns = std::max(cap.x, 1);
        return {columns, (desiredCells + columns - 1) / columns};
    }
    const int rows = std::max(cap.y, 1);
    return {(desiredCells + rows - 1) / rows, rows};
}

// ------------------------------------------------------------------------------------------ the thing in the hand

void CUIDragDropListEx::CreateDragItem(CUICellItem* itm, bool by_pad)
{
    CUIWindow* const holder = GetParent();
    if (m_drag_item || !holder)
        return;
    m_drag_item = itm->CreateDragItem(by_pad);
    if (!m_drag_item)
        return;

    s_drag_from = this;
    holder->SetCapture(m_drag_item, true);
    if (by_pad)
        holder->SetKeyboardCapture(m_drag_item, true);
    CarryBegins(*itm, by_pad);
}

void CUIDragDropListEx::DestroyDragItem()
{
    if (!m_drag_item || s_drag_from != this)
        return;

    CUIDragItem* item = std::exchange(m_drag_item, nullptr);
    s_drag_from = nullptr;
    if (CUIWindow* const holder = GetParent())
    {
        holder->SetCapture(nullptr, false);
        if (item->ByPad())
            holder->SetKeyboardCapture(nullptr, false);
    }
    delete_data(item);
    CarryEnds();
}

void CUIDragDropListEx::CancelDrag()
{
    if (!m_drag_item || s_drag_from != this)
        return;
    const bool by_pad = m_drag_item->ByPad();
    CUICellItemRef cell;
    cell = m_drag_item->ParentItem();
    DestroyDragItem();
    if (by_pad && cell && cell->OwnerList() == this)
        UI().Focus().SetFocused(cell);
}

void CUIDragDropListEx::CarryBegins(CUICellItem& cell, bool by_pad)
{
    const CUIWindow* const top = GetTop();
    for (CUIDragDropListEx* list : s_lists)
    {
        if (!list->IsFocusValuable(top, nullptr))
            continue;
        list->StayAwake(true);
        list->m_container->Stale();
        if (by_pad)
            list->MakePlaces(cell);
    }
}

void CUIDragDropListEx::CarryEnds()
{
    for (CUIDragDropListEx* list : s_lists)
    {
        list->StayAwake(false);
        list->m_container->m_drop = {};
        list->m_container->Stale();
        if (!list->m_places)
            continue;
        list->DetachChild(std::exchange(list->m_places, nullptr));
        list->m_container->Enable(true);
    }
}

// The cells give way to the places: every one the thing fits into, and the things it may be put onto.
void CUIDragDropListEx::MakePlaces(CUICellItem& cell)
{
    m_container->Enable(false);
    m_places = xr_new<CUIWindow>("Places");
    m_places->SetAutoDelete(true);
    m_places->SetWndRect(m_container->GetWndRect());
    AttachChild(m_places);
    if (!MayTake(cell))
        return;

    const auto add = [this](const Frect& rect) { m_places->AttachChild(xr_new<CUICarryPlace>(rect)); };
    const Ivector2 capacity = CellsCapacity();
    if (GetVirtualCells() || capacity.x * capacity.y == 1)
    {
        add(Frect().set(0.f, 0.f, GetWidth(), GetHeight()));
        return;
    }

    Fvector2 corner;
    m_container->GetAbsolutePos(corner);
    for (int y = 0; y < capacity.y; ++y)
        for (int x = 0; x < capacity.x && m_places->GetChildNum() < g_item_grid->pad_places; ++x)
            if (const SCellArea area = AreaFor(cell, {x, y}); !area.Empty())
                add(m_container->Span(area).add(-corner.x, -corner.y));
    for (const CUIWindow* w : m_container->GetChildWndList())
    {
        const auto* other = static_cast<const CUICellItem*>(w);
        if (other != &cell && !other->m_filtered_out && AreaFor(cell, other->m_place).Empty())
            add(other->GetWndRect());
    }
}

SCellArea CUIDragDropListEx::AreaFor(CUICellItem& cell, const Ivector2& at)
{
    // What lies here gives way to itself.
    const CUICellItem* const but = cell.OwnerList() == this && !cell.ChildsCount() ? &cell : nullptr;
    if (!m_container->IsRoomFree(at, cell.GetGridSize(), but))
        return {};
    const Ivector2 size = m_container->Laid(cell.GetGridSize());
    return {at.x, at.y, size.x, size.y};
}

void CUIDragDropListEx::FollowDrag()
{
    Frect area;
    GetAbsoluteRect(area);
    const Fvector2 cursor = GetUICursor().GetCursorPosition();
    if (area.in(cursor))
    {
        if (!m_drag_item->BackList())
            m_drag_item->SetBackList(this);

        // Held at an edge, the list goes on; a gamepad scrolls it by its steps.
        const float edge = std::min(float(CellSize().y), area.height() * g_item_grid->edge_scroll_zone);
        if (!m_drag_item->ByPad() && m_vScrollBar->IsShown() && edge > 0.0f &&
            Device.dwTimeContinual - m_drag_scrolled >= g_item_grid->edge_scroll_every)
        {
            if (cursor.y >= area.rb.y - edge)
            {
                m_vScrollBar->TryScrollInc();
                m_drag_scrolled = Device.dwTimeContinual;
            }
            else if (cursor.y <= area.lt.y + edge)
            {
                m_vScrollBar->TryScrollDec();
                m_drag_scrolled = Device.dwTimeContinual;
            }
        }
    }
    else if (m_drag_item->BackList() == this)
        m_drag_item->SetBackList(nullptr);

    m_container->m_drop = DropArea();
}

SCellArea CUIDragDropListEx::DropArea()
{
    CUICellItem* cell = m_drag_item && m_drag_item->BackList() == this ? m_drag_item->ParentItem() : nullptr;
    if (!cell || !MayTake(*cell))
        return {};
    const Ivector2 capacity = CellsCapacity();
    if (GetVirtualCells())
    {
        // Who does not answer whether it takes the thing shows it by the light.
        if (!m_f_may_take && !m_highlighted)
            return {};
        return {0, 0, capacity.x, capacity.y};
    }
    return AreaFor(*cell, PickCell(GetDragItemPosition()));
}

Fvector2 CUIDragDropListEx::GetDragItemPosition()
{
    return m_drag_item ? m_drag_item->GetFirstCell() : GetUICursor().GetCursorPosition();
}

void CUIDragDropListEx::OnDragEvent(CUIDragItem* drag_item, bool b_receive)
{
    if (m_f_drag_event)
        m_f_drag_event(drag_item, b_receive);
}

// ------------------------------------------------------------------------------------------------- what the cells tell

// `pData`: a gamepad takes it.
void CUIDragDropListEx::OnItemStartDragging(CUIWindow* w, void* pData)
{
    OnItemSelected(w, pData);
    CUICellItem* itm = smart_cast<CUICellItem*>(w);

    if (itm != m_selected_item)
        return;

    if (m_f_item_start_drag && m_f_item_start_drag(itm))
        return;

    CreateDragItem(itm, pData != nullptr);
}

void CUIDragDropListEx::OnItemDrop(CUIWindow* w, void* pData)
{
    OnItemSelected(w, pData);
    CUICellItem* itm = smart_cast<CUICellItem*>(w);

    if (m_f_item_drop && m_f_item_drop(itm))
    {
        DestroyDragItem();
        return;
    }

    CUIDragDropListEx* old_owner = itm->OwnerList();
    CUIDragDropListEx* new_owner = m_drag_item ? m_drag_item->BackList() : nullptr;

    const bool stays = old_owner == new_owner && !GetCustomPlacement();

    if (old_owner && new_owner && !stays)
    {
        CUICellItem* i = old_owner->RemoveItem(itm, old_owner == new_owner);
        while (i->ChildsCount())
        {
            CUICellItem* child = i->PopChild(nullptr);
            new_owner->SetItem(child, old_owner->GetDragItemPosition());
        }
        new_owner->SetItem(i, old_owner->GetDragItemPosition());
    }
    DestroyDragItem();
}

void CUIDragDropListEx::OnItemDBClick(CUIWindow* w, void* pData)
{
    OnItemSelected(w, pData);
    CUICellItem* itm = smart_cast<CUICellItem*>(w);

    if (m_f_item_db_click && m_f_item_db_click(itm))
    {
        DestroyDragItem();
        return;
    }

    CUIDragDropListEx* old_owner = itm->OwnerList();
    if (old_owner && old_owner->GetCustomPlacement())
    {
        CUICellItem* i = old_owner->RemoveItem(itm, true);
        old_owner->SetItem(i);
    }

    DestroyDragItem();
}

void CUIDragDropListEx::OnItemSelected(CUIWindow* w, void* /*pData*/)
{
    m_selected_item = smart_cast<CUICellItem*>(w);
    VERIFY(m_selected_item);
    if (m_f_item_selected)
        m_f_item_selected(m_selected_item);
}

void CUIDragDropListEx::OnItemFocusReceived(CUIWindow* w, void* /*pData*/)
{
    if (m_f_item_focus_received)
        m_f_item_focus_received(smart_cast<CUICellItem*>(w));
}

void CUIDragDropListEx::OnItemFocusLost(CUIWindow* w, void* /*pData*/)
{
    if (m_f_item_focus_lost)
        m_f_item_focus_lost(smart_cast<CUICellItem*>(w));
}

void CUIDragDropListEx::OnItemFocusedUpdate(CUIWindow* w, void* /*pData*/)
{
    if (m_f_item_focused_update)
        m_f_item_focused_update(smart_cast<CUICellItem*>(w));
}

void CUIDragDropListEx::OnItemRButtonClick(CUIWindow* w, void* /*pData*/)
{
    if (m_f_item_rbutton_click)
        m_f_item_rbutton_click(smart_cast<CUICellItem*>(w));
}

void CUIDragDropListEx::OnItemLButtonClick(CUIWindow* w, void* /*pData*/)
{
    if (m_f_item_lbutton_click)
        m_f_item_lbutton_click(smart_cast<CUICellItem*>(w));
}

// ------------------------------------------------------------------------------------------------- the things

void CUIDragDropListEx::Show(std::span<const ui::ItemView> things)
{
    xr_vector<const ui::ItemView*> given;
    given.reserve(things.size());
    for (const ui::ItemView& thing : things)
        given.push_back(&thing);
    ShowThings(given);
}

void CUIDragDropListEx::Show(const ui::List<ui::ItemView>& things)
{
    xr_vector<const ui::ItemView*> given;
    given.reserve(things.Size());
    for (const auto& row : things.Rows())
        given.push_back(&row.value);
    ShowThings(given);
}

void CUIDragDropListEx::ShowThings(const xr_vector<const ui::ItemView*>& things)
{
    xr_unordered_map<u16, const ui::ItemView*> wanted;
    wanted.reserve(things.size());
    for (const ui::ItemView* thing : things)
        wanted.try_emplace(thing->id, thing);

    // A cell that leaves a stack changes its thing with another one: here is what lies in which.
    xr_unordered_map<u16, CUICellItem*> here;
    const auto note = [&here](CUICellItem* cell) { here[cell->id()] = cell; };
    const auto take = [&](u16 id)
    {
        CUICellItem* const cell = here[id];
        CUICellItem* const out = RemoveItem(cell, false);
        if (cell != out)
            note(cell);
        here.erase(id);
        return out;
    };

    for (CUIWindow* w : m_container->GetChildWndList())
    {
        CUICellItem* const root = static_cast<CUICellItem*>(w);
        note(root);
        for (u32 i = 0; i < root->ChildsCount(); ++i)
            note(root->Child(i));
    }

    // The gone first: they free their places.
    xr_vector<u16> gone, moved;
    for (const auto& [id, cell] : here)
    {
        const auto it = wanted.find(id);
        if (it == wanted.end())
        {
            gone.push_back(id);
            continue;
        }
        const ui::ItemView& now = *it->second;
        const ui::ItemView& was = cell->view();
        const bool expected = std::ranges::any_of(m_expected, [&](const SExpected& e) { return e.id == id; });
        if (expected || now.stack != was.stack || !now.size.similar(was.size))
            moved.push_back(id);
        else
        {
            cell->Show(now);
            cell->m_state = CellState(cell);
        }
    }
    std::ranges::sort(gone);
    std::ranges::sort(moved);
    for (const u16 id : gone)
    {
        if (s_drag_from == this && m_drag_item->id() == id)
            DestroyDragItem();
        CUICellItem* out = take(id);
        if (out == m_selected_item)
            m_selected_item = nullptr;
        delete_data(out);
    }

    LAYOUT loose;
    loose.reserve(moved.size());
    for (const u16 id : moved)
    {
        CUICellItem* const cell = here[id];
        Ivector2 at = TakeExpected(id);
        if (at.x < 0 && !cell->ChildsCount() && IsOwner(cell))
            at = cell->m_place;
        CUICellItem* const out = take(id);
        out->Show(*wanted[id]);
        loose.emplace_back(out, at);
    }
    for (const auto& [cell, at] : loose)
    {
        PutWhere(cell, at);
        note(cell);
    }

    for (const ui::ItemView* thing : things)
    {
        if (here.contains(thing->id))
            continue;
        CUICellItem* const cell = create_cell_item(*thing);
        note(cell);
        PutWhere(cell, TakeExpected(thing->id));
    }

    std::erase_if(m_expected, [](const SExpected& e) { return e.till < Device.dwTimeContinual; });
    // The rounds of a stack are told by its first box.
    for (CUIWindow* w : m_container->GetChildWndList())
        static_cast<CUICellItem*>(w)->Recount();
    TrimRows();
    RefreshCellStates();
    ContentChanged();
}

CUICellItem* CUIDragDropListEx::Find(u16 id)
{
    for (CUIWindow* w : m_container->GetChildWndList())
    {
        CUICellItem* const root = static_cast<CUICellItem*>(w);
        if (root->id() == id)
            return root;
        for (u32 i = 0; i < root->ChildsCount(); ++i)
            if (root->Child(i)->id() == id)
                return root->Child(i);
    }
    return nullptr;
}

void CUIDragDropListEx::Expect(u16 id, Ivector2 cell)
{
    std::erase_if(m_expected, [id](const SExpected& e) { return e.id == id; });
    m_expected.push_back({id, cell, Device.dwTimeContinual + g_item_grid->arrival_patience});
}

Ivector2 CUIDragDropListEx::TakeExpected(u16 id)
{
    const auto it = std::ranges::find(m_expected, id, &SExpected::id);
    if (it == m_expected.end())
        return Nowhere;
    const Ivector2 cell = it->cell;
    m_expected.erase(it);
    return cell;
}

void CUIDragDropListEx::PutWhere(CUICellItem* itm, const Ivector2& cell)
{
    // A row below the last one is as good as any.
    const int below = cell.y + m_container->Laid(itm->GetGridSize()).y;
    if (IsAutoGrow() && cell.x >= 0 && cell.y >= 0 && cell.y <= CellsCapacity().y)
        while (below > CellsCapacity().y)
            m_container->Grow();
    if (m_container->IsRoomFree(cell, itm->GetGridSize()))
        SetItem(itm, cell);
    else
        SetItem(itm);
}

void CUIDragDropListEx::Adopt(CUICellItem* itm)
{
    itm->SetWindowName("cell_item");
    Register(itm);
    itm->SetOwnerList(this);
    itm->m_state = CellState(itm);
}

void CUIDragDropListEx::Place(CUICellItem* itm, const Ivector2& cell_pos)
{
    m_container->PlaceItemAtPos(itm, cell_pos);
    Adopt(itm);
    ContentChanged();
}

void CUIDragDropListEx::ParkItem(CUICellItem* itm)
{
    itm->m_filtered_out = true;
    itm->Show(false);
    m_container->AttachChild(itm);
    Adopt(itm);
    ContentChanged();
}

void CUIDragDropListEx::ContentChanged()
{
    m_container->Stale();
    ShowIndicator();
}

void CUIDragDropListEx::SetItem(CUICellItem* itm) // auto
{
    if (m_container->AddSimilar(itm))
        return;
    const Ivector2 cell = PassesFilter(itm) ? m_container->FindFreeCell(itm->GetGridSize()) : Nowhere;
    if (cell.x >= 0)
        Place(itm, cell);
    else
        ParkItem(itm);
}

void CUIDragDropListEx::SetItem(CUICellItem* itm, Fvector2 abs_pos) // start at cursor pos
{
    const Ivector2 cell = m_container->PickCell(abs_pos);
    if (m_container->IsRoomFree(cell, itm->GetGridSize()))
        SetItem(itm, cell);
    else
        SetItem(itm);
}

void CUIDragDropListEx::SetItem(CUICellItem* itm, Ivector2 cell_pos) // start at cell
{
    if (m_container->AddSimilar(itm))
        return;
    if (!PassesFilter(itm))
    {
        ParkItem(itm);
        return;
    }
    R_ASSERT(m_container->IsRoomFree(cell_pos, itm->GetGridSize()));
    Place(itm, cell_pos);
}

CUICellItem* CUIDragDropListEx::RemoveItem(CUICellItem* itm, bool force_root)
{
    CUICellItem* i = m_container->RemoveItem(itm, force_root);
    i->SetOwnerList(nullptr);
    std::erase_if(m_unfiltered_layout, [i](const auto& entry) { return entry.first == i; });
    ContentChanged();
    return i;
}

void CUIDragDropListEx::ClearAll(bool bDestroy)
{
    DestroyDragItem();
    m_container->ClearAll(bDestroy);
    m_unfiltered_layout.clear();
    m_selected_item = nullptr;
    ResetCellsCapacity();
    ReinitScroll();
    ContentChanged();
}

xr_vector<CUICellItem*> CUIDragDropListEx::GetShownItems()
{
    xr_vector<CUICellItem*> cells;
    for (CUIWindow* w : m_container->GetChildWndList())
    {
        CUICellItem* itm = static_cast<CUICellItem*>(w);
        if (!itm->m_filtered_out)
            cells.push_back(itm);
    }
    return cells;
}

void CUIDragDropListEx::DestroyItems(const xr_vector<CUICellItem*>& cells)
{
    DestroyDragItem();
    for (CUICellItem* itm : cells)
    {
        if (itm == m_selected_item)
            m_selected_item = nullptr;
        CUICellItem* removed = RemoveItem(itm, true);
        delete_data(removed);
    }
}

u32 CUIDragDropListEx::ItemsCount() { return u32(m_container->GetChildWndList().size()); }
bool CUIDragDropListEx::IsOwner(CUICellItem* itm) { return m_container->IsChild(itm); }
CUICellItem* CUIDragDropListEx::GetItemIdx(u32 idx)
{
    R_ASSERT(idx < ItemsCount());
    return static_cast<CUICellItem*>(m_container->GetChildWndList()[idx]);
}

// ----------------------------------------------------------------------------------------- the filter, the layout

CUIDragDropListEx::LAYOUT CUIDragDropListEx::Layout()
{
    LAYOUT layout;
    layout.reserve(ItemsCount());
    for (CUIWindow* w : m_container->GetChildWndList())
    {
        CUICellItem* itm = static_cast<CUICellItem*>(w);
        if (!itm->m_filtered_out)
            layout.emplace_back(itm, itm->m_place);
    }
    return layout;
}

void CUIDragDropListEx::Compact() { Relayout({}, IsAutoGrow() ? m_orig_cell_capacity : CellsCapacity()); }

void CUIDragDropListEx::SetCellFilter(const CELL_FILTER& filter)
{
    if (!HasCellFilter())
    {
        if (filter.empty())
            return;
        // The layout to come back to once the filter is gone.
        m_unfiltered_layout = Layout();
    }

    m_cell_filter = filter;
    LAYOUT first;
    if (!HasCellFilter())
        first.swap(m_unfiltered_layout);
    Relayout(first, IsAutoGrow() ? m_orig_cell_capacity : CellsCapacity());
    ReinitScroll();
}

void CUIDragDropListEx::Relayout(const LAYOUT& first, const Ivector2& capacity)
{
    // Roots only: a grouped child travels with its root and never had a place of its own.
    xr_vector<CUICellItem*> roots;
    roots.reserve(ItemsCount());
    for (CUIWindow* w : m_container->GetChildWndList())
        roots.push_back(static_cast<CUICellItem*>(w));

    m_container->ClearCells();
    for (CUICellItem* itm : roots)
        m_container->DetachChild(itm);
    m_container->SetCellsCapacity(capacity);

    for (const auto& [itm, pos] : first)
    {
        if (std::ranges::find(roots, itm) == roots.end() || !PassesFilter(itm))
            continue;
        while (IsAutoGrow() && pos.y + m_container->Laid(itm->GetGridSize()).y > CellsCapacity().y)
            m_container->Grow();
        if (m_container->IsRoomFree(pos, itm->GetGridSize()))
            Place(itm, pos);
    }

    xr_vector<CUICellItem*> rest;
    for (CUICellItem* itm : roots)
    {
        if (itm->GetParent())
            continue;
        // A list of a fixed size that cannot take the cell would lay itself out from inside this very call: keeping the
        // cell off the grid is the gentler failure.
        if (PassesFilter(itm) && (IsAutoGrow() || m_container->HasFreeSpace(itm->GetGridSize())))
        {
            if (const Ivector2 cell = m_container->FindFreeCell(itm->GetGridSize()); cell.x >= 0)
            {
                Place(itm, cell);
                continue;
            }
        }
        rest.push_back(itm);
    }
    for (CUICellItem* itm : rest)
        ParkItem(itm);
}

void CUIDragDropListEx::TrimRows()
{
    if (!IsAutoGrow())
        return;
    int rows = CellsCapacity().y;
    while (rows > m_orig_cell_capacity.y && m_container->RowEmpty(rows - 1))
        --rows;
    if (rows != CellsCapacity().y)
        m_container->SetCellsCapacity({CellsCapacity().x, rows});
}

void CUIDragDropListEx::SetCellState(const CELL_STATE& state)
{
    m_cell_state = state;
    RefreshCellStates();
}

void CUIDragDropListEx::RefreshCellStates()
{
    for (CUIWindow* w : m_container->GetChildWndList())
    {
        CUICellItem* itm = static_cast<CUICellItem*>(w);
        itm->m_state = CellState(itm);
    }
}

void CUIDragDropListEx::clear_select_armament() { m_container->clear_select_armament(); }

// ------------------------------------------------------------------------------------------------- the view

void CUIDragDropListEx::Update()
{
    inherited::Update();
    if (m_drag_item)
        FollowDrag();
}

void CUIDragDropListEx::GetClientArea(Frect& r)
{
    GetAbsoluteRect(r);
    if (m_vScrollBar->GetVisible() || m_flags.test(flAlwaysShowScroll))
        r.rb.x -= m_vScrollBar->GetWidth();
}

void CUIDragDropListEx::ReinitScroll()
{
    m_vScrollBar->SetScrollPos(0);
    KeepScroll();
}

void CUIDragDropListEx::KeepScroll()
{
    const float beyond = m_container->GetHeight() - GetHeight();
    const bool shown = beyond > 0.f || m_flags.test(flAlwaysShowScroll);
    m_vScrollBar->Show(shown);
    m_vScrollBar->Enable(shown);
    m_vScrollBar->SetRange(0, std::max(iFloor(beyond), 0));
    m_vScrollBar->SetStepSize(CellSize().y / g_item_grid->scroll_part);
    m_vScrollBar->SetPageSize(1);
    ScrollTo(ScrollPos());
}

void CUIDragDropListEx::ScrollTo(int pos)
{
    m_vScrollBar->SetScrollPos(pos);
    MoveContents(float(ScrollPos()));
}

void CUIDragDropListEx::MoveContents(const float to)
{
    const Fvector2 at{m_container->GetWndPos().x, -to};
    m_container->SetWndPos(at);
    if (m_places)
        m_places->SetWndPos(at);
}

void CUIDragDropListEx::OnScrollV(CUIWindow* /*w*/, void* /*pData*/) { MoveContents(float(ScrollPos())); }
int CUIDragDropListEx::ScrollPos() { return m_vScrollBar->GetScrollPos(); }
bool CUIDragDropListEx::Scrolls() const { return m_vScrollBar->IsShown(); }

void CUIDragDropListEx::Reveal(const CUIWindow& inner)
{
    if (!Scrolls())
        return;
    Frect own, its;
    GetAbsoluteRect(own);
    inner.GetAbsoluteRect(its);
    const bool above = its.lt.y < own.lt.y || its.height() > own.height();
    const float by = above ? its.lt.y - own.lt.y : std::max(its.rb.y - own.rb.y, 0.f);
    if (!fis_zero(by))
        ScrollTo(ScrollPos() + (by < 0.f ? iFloor(by) : iCeil(by)));
}

bool CUIDragDropListEx::OnMouseAction(float x, float y, EUIMessages mouse_action)
{
    const bool taken = inherited::OnMouseAction(x, y, mouse_action);
    if (!m_vScrollBar->IsShown() || (mouse_action != WINDOW_MOUSE_WHEEL_DOWN && mouse_action != WINDOW_MOUSE_WHEEL_UP))
        return taken;

    for (int i = 0; i < g_item_grid->wheel_steps; ++i)
    {
        if (mouse_action == WINDOW_MOUSE_WHEEL_DOWN)
            m_vScrollBar->TryScrollInc();
        else
            m_vScrollBar->TryScrollDec();
    }
    return true;
}

bool CUIDragDropListEx::ScrollAt(const Fvector2& /*at*/, const float by)
{
    if (!Scrolls())
        return false;
    const float to = clampr(by - m_container->GetWndPos().y, 0.f, float(m_vScrollBar->GetMaxRange()));
    m_vScrollBar->SetScrollPos(iFloor(to));
    MoveContents(to);
    return true;
}

const Ivector2& CUIDragDropListEx::CellsCapacity() { return m_container->CellsCapacity(); }

void CUIDragDropListEx::SetCellsCapacity(const Ivector2 c)
{
    const Ivector2 now = CellsCapacity();
    if (c.x == now.x && c.y == now.y)
        return;
    if (ItemsCount())
        Relayout(Layout(), c);
    else
        m_container->SetCellsCapacity(c);
}

void CUIDragDropListEx::SetMaxCellsCapacity(const Ivector2& c)
{
    m_max_cell_capacity = c;
    const Ivector2& curCap = CellsCapacity();
    if (curCap.x > c.x || curCap.y > c.y)
        SetCellsCapacity({std::min(curCap.x, c.x), std::min(curCap.y, c.y)});
    m_container->Stale();
}

const Ivector2& CUIDragDropListEx::CellSize() { return m_container->CellSize(); }
const Ivector2& CUIDragDropListEx::CellsSpacing() { return m_container->CellsSpacing(); }
void CUIDragDropListEx::SetCellSize(const Ivector2 new_sz) { m_container->SetCellSize(new_sz); }
void CUIDragDropListEx::SetCellsSpacing(const Ivector2& new_sz) { m_container->SetCellsSpacing(new_sz); }

void CUIDragDropListEx::SetCellsVertAlignment(xr_string alignment)
{
    m_virtual_cells_alignment.y = alignment.contains('t') ? 0 : alignment.contains('b') ? 2 : 1;
}

void CUIDragDropListEx::SetCellsHorizAlignment(xr_string alignment)
{
    m_virtual_cells_alignment.x = alignment.contains('l') ? 0 : alignment.contains('r') ? 2 : 1;
}

Ivector2 CUIDragDropListEx::PickCell(const Fvector2& abs_pos) { return m_container->PickCell(abs_pos); }
CUICell& CUIDragDropListEx::GetCellIdx(size_t idx) { return m_container->GetCellIdx(idx); }
CUICell& CUIDragDropListEx::GetCellAt(const Ivector2& pos) { return m_container->GetCellAt(pos); }

// =================================================================================================

CUICellContainer::CUICellContainer(CUIDragDropListEx* parent)
    : CUIWindow(CUICellContainer::GetDebugType()), m_pParentDragDropList(parent)
{
    hShader->create("hud" DELIMITER "fog_of_war", g_item_grid->cells.c_str());
}

Ivector2 CUICellContainer::Laid(const Ivector2& size) const
{
    return m_pParentDragDropList->GetVerticalPlacement() ? Ivector2{size.y, size.x} : size;
}

bool CUICellContainer::AddSimilar(CUICellItem* itm)
{
    if (!m_pParentDragDropList->IsGrouping() || itm->ChildsCount())
        return false;
    CUICellItem* like = FindSimilar(itm);
    if (!like)
        return false;

    like->PushChild(itm);
    itm->SetOwnerList(m_pParentDragDropList);
    m_pParentDragDropList->ContentChanged();
    return true;
}

CUICellItem* CUICellContainer::FindSimilar(CUICellItem* itm)
{
    for (CUIWindow* w : m_ChildWndList)
        if (auto* other = static_cast<CUICellItem*>(w); other != itm && other->EqualTo(itm))
            return other;
    return nullptr;
}

void CUICellContainer::PlaceItemAtPos(CUICellItem* itm, const Ivector2& cell_pos)
{
    if (itm->m_filtered_out)
    {
        itm->m_filtered_out = false;
        itm->Show(true);
    }

    const Ivector2 size = Laid(itm->GetGridSize());
    for (int x = 0; x < size.x; ++x)
        for (int y = 0; y < size.y; ++y)
            GetCellAt({cell_pos.x + x, cell_pos.y + y}).SetItem(itm, x == 0 && y == 0);
    itm->m_place = cell_pos;
    itm->SetWndSize({float(m_cellSize.x * size.x), float(m_cellSize.y * size.y)});

    const Fvector2 step{float(m_cellSize.x + m_cellSpacing.x), float(m_cellSize.y + m_cellSpacing.y)};
    if (m_pParentDragDropList->GetVirtualCells())
    {
        const Ivector2 alignment = m_pParentDragDropList->GetVirtualCellsAlignment();
        const Fvector2 free{m_pParentDragDropList->GetWidth() - float(size.x) * step.x,
            m_pParentDragDropList->GetHeight() - float(size.y) * step.y};
        itm->SetWndPos({free.x * float(alignment.x) * 0.5f, free.y * float(alignment.y) * 0.5f});
    }
    else
        itm->SetWndPos({step.x * float(cell_pos.x), step.y * float(cell_pos.y)});

    AttachChild(itm);
}

CUICellItem* CUICellContainer::RemoveItem(CUICellItem* itm, bool force_root)
{
    for (CUIWindow* w : m_ChildWndList)
        if (auto* root = static_cast<CUICellItem*>(w); root->HasChild(itm))
            return root->PopChild(itm);

    if (!force_root && itm->ChildsCount())
        return itm->PopChild(nullptr);

    // A filtered-out cell holds no place in the grid.
    if (itm->m_filtered_out)
    {
        itm->m_filtered_out = false;
        itm->Show(true);
    }
    else
    {
        const Ivector2 pos = GetItemPos(itm);
        const Ivector2 size = Laid(itm->GetGridSize());
        for (int x = 0; x < size.x; ++x)
            for (int y = 0; y < size.y; ++y)
                GetCellAt({pos.x + x, pos.y + y}).Clear();
        m_full_rows = std::min(m_full_rows, pos.y);
    }

    itm->m_place.set(-1, -1);
    itm->SetOwnerList(nullptr);
    DetachChild(itm);
    return itm;
}

void CUICellContainer::ClearCells()
{
    for (CUICell& cell : m_cells)
    {
        if (cell.m_item)
            cell.m_item->m_place.set(-1, -1);
        cell.Clear();
    }
    m_full_rows = 0;
}

bool CUICellContainer::RowEmpty(int row) const
{
    const auto begin = m_cells.begin() + ptrdiff_t(row) * m_cellsCapacity.x;
    return std::all_of(begin, begin + m_cellsCapacity.x, [](const CUICell& cell) { return cell.Empty(); });
}

bool CUICellContainer::FindRoom(const Ivector2& size, Ivector2& pos)
{
    const auto full = [this](int row)
    {
        const auto begin = m_cells.begin() + ptrdiff_t(row) * m_cellsCapacity.x;
        return std::none_of(begin, begin + m_cellsCapacity.x, [](const CUICell& cell) { return cell.Empty(); });
    };
    while (m_full_rows < m_cellsCapacity.y && full(m_full_rows))
        ++m_full_rows;

    const Ivector2 laid = Laid(size);
    for (pos.y = m_full_rows; pos.y <= m_cellsCapacity.y - laid.y; ++pos.y)
        for (pos.x = 0; pos.x <= m_cellsCapacity.x - laid.x; ++pos.x)
            if (IsRoomFree(pos, size))
                return true;
    return false;
}

Ivector2 CUICellContainer::FindFreeCell(const Ivector2& size)
{
    Ivector2 pos{};
    if (FindRoom(size, pos))
        return pos;

    if (m_pParentDragDropList->IsAutoGrow() && Laid(size).x <= m_cellsCapacity.x)
    {
        do
            Grow();
        while (!FindRoom(size, pos));
        return pos;
    }

    m_pParentDragDropList->Compact();
    if (FindRoom(size, pos))
        return pos;
    Msg("! %s: no room for a thing of %dx%d cells", m_pParentDragDropList->WindowName().c_str(), size.x, size.y);
    return CUIDragDropListEx::Nowhere;
}

bool CUICellContainer::HasFreeSpace(const Ivector2& size)
{
    Ivector2 pos;
    return FindRoom(size, pos);
}

bool CUICellContainer::IsRoomFree(const Ivector2& pos, const Ivector2& size, const CUICellItem* but)
{
    const Ivector2 laid = Laid(size);
    if (!ValidCell(pos) || !ValidCell({pos.x + laid.x - 1, pos.y + laid.y - 1}))
        return false;
    for (int y = pos.y; y < pos.y + laid.y; ++y)
        for (int x = pos.x; x < pos.x + laid.x; ++x)
            if (const CUICellItem* item = GetCellAt({x, y}).m_item; item && item != but)
                return false;
    return true;
}

void CUICellContainer::SetCellsCapacity(const Ivector2& c)
{
    m_cellsCapacity = c;
    m_cells.resize(size_t(c.x) * c.y);
    m_full_rows = 0;
    ReinitSize();
}

void CUICellContainer::SetCellSize(const Ivector2& new_sz)
{
    m_cellSize = new_sz;
    ReinitSize();
}

void CUICellContainer::SetCellsSpacing(const Ivector2& c)
{
    m_cellSpacing = c;
    ReinitSize();
}

CUICell& CUICellContainer::GetCellIdx(size_t idx)
{
    R_ASSERT2(idx < m_cells.size(), "Trying to perform out of bounds");
    return m_cells[idx];
}

CUICell& CUICellContainer::GetCellAt(const Ivector2& pos)
{
    R_ASSERT(ValidCell(pos));
    return m_cells[size_t(m_cellsCapacity.x) * pos.y + pos.x];
}

Ivector2 CUICellContainer::GetItemPos(CUICellItem* itm)
{
    R_ASSERT(ValidCell(itm->m_place) && GetCellAt(itm->m_place).m_item == itm);
    return itm->m_place;
}

void CUICellContainer::ReinitSize()
{
    SetWndSize({float((m_cellSize.x + m_cellSpacing.x) * m_cellsCapacity.x - m_cellSpacing.x),
        float((m_cellSize.y + m_cellSpacing.y) * m_cellsCapacity.y - m_cellSpacing.y)});
    m_pParentDragDropList->KeepScroll();
    Stale();
}

void CUICellContainer::Grow()
{
    m_cells.resize(m_cells.size() + m_cellsCapacity.x);
    ++m_cellsCapacity.y;
    ReinitSize();
}

bool CUICellContainer::ValidCell(const Ivector2& pos) const
{
    return pos.x >= 0 && pos.y >= 0 && pos.x < m_cellsCapacity.x && pos.y < m_cellsCapacity.y;
}

void CUICellContainer::ClearAll(bool bDestroy)
{
    ClearCells();
    while (!m_ChildWndList.empty())
    {
        CUICellItem* cell = static_cast<CUICellItem*>(m_ChildWndList.back());
        VERIFY(!cell->IsAutoDelete());
        DetachChild(cell);
        if (bDestroy)
        {
            delete_data(cell);
            continue;
        }
        while (cell->ChildsCount())
            cell->PopChild(nullptr);
    }
}

Ivector2 CUICellContainer::PickCell(const Fvector2& abs_pos)
{
    Fvector2 ap;
    GetAbsolutePos(ap);
    ap.sub(abs_pos, ap);
    // The capacity comes from config and a container slot can carry 0 - then the spacing term is
    // an integer division by zero while an item is dragged over it. Spacing only means anything
    // between two cells, so with fewer than two the step is the bare cell size.
    const int spacing_x = m_cellsCapacity.x > 1 ? m_cellSpacing.x * (m_cellsCapacity.x - 1) / m_cellsCapacity.x : 0;
    const int spacing_y = m_cellsCapacity.y > 1 ? m_cellSpacing.y * (m_cellsCapacity.y - 1) / m_cellsCapacity.y : 0;
    const int step_x = m_cellSize.x + spacing_x;
    const int step_y = m_cellSize.y + spacing_y;
    const Ivector2 cell{step_x ? iFloor(ap.x / step_x) : -1, step_y ? iFloor(ap.y / step_y) : -1};
    return ValidCell(cell) ? cell : CUIDragDropListEx::Nowhere;
}

void CUICellContainer::clear_select_armament()
{
    for (CUIWindow* w : m_ChildWndList)
        static_cast<CUICellItem*>(w)->m_select_armament = false;
}

// ------------------------------------------------------------------------------------------------- the drawing

SCellArea CUICellContainer::VisibleCells()
{
    Frect area, own;
    m_pParentDragDropList->GetClientArea(area);
    GetAbsoluteRect(own);
    const auto visible = [](float from, float to, int step, int count, int& first, int& many)
    {
        first = step > 0 ? std::clamp(iFloor((from + EPS) / float(step)), 0, count) : 0;
        many = step > 0 ? std::clamp(iCeil((to - EPS) / float(step)), first, count) - first : count;
    };
    SCellArea cells;
    area.sub(own.lt.x, own.lt.y);
    visible(area.lt.x, area.rb.x, m_cellSize.x + m_cellSpacing.x, m_cellsCapacity.x, cells.x, cells.columns);
    visible(area.lt.y, area.rb.y, m_cellSize.y + m_cellSpacing.y, m_cellsCapacity.y, cells.y, cells.rows);
    return cells;
}

Frect CUICellContainer::Span(const SCellArea& cells) const
{
    Frect own;
    GetAbsoluteRect(own);
    const Fvector2 step{float(m_cellSize.x + m_cellSpacing.x), float(m_cellSize.y + m_cellSpacing.y)};
    const Fvector2 lt{own.lt.x + float(cells.x) * step.x, own.lt.y + float(cells.y) * step.y};
    return Frect().set(lt.x, lt.y, lt.x + float(cells.columns) * step.x - float(m_cellSpacing.x),
        lt.y + float(cells.rows) * step.y - float(m_cellSpacing.y));
}

// A slot's virtual cells place the item off the grid, aligned in the list: its own window then.
Frect CUICellContainer::PlaceOf(const CUICellItem& item) const
{
    if (m_pParentDragDropList->GetVirtualCells())
    {
        Frect rect;
        item.GetAbsoluteRect(rect);
        return rect;
    }
    const Ivector2 size = Laid(item.GetGridSize());
    return Span({item.m_place.x, item.m_place.y, size.x, size.y});
}

// Nothing is chosen while something is carried: the places are.
bool CUICellContainer::Focused(const CUICellItem& item) const
{
    return item.CursorOverWindow() && !CUIDragDropListEx::m_drag_item;
}

SUIGridLooks::Look CUICellContainer::LookOf(CUICellItem& item) const
{
    const bool focused = Focused(item);
    if ((item.m_state & CUIDragDropListEx::cellRefused) || (focused && item.view().refused))
        return SUIGridLooks::Blocked;
    if (item.m_cur_mark)
        return SUIGridLooks::Marked;
    if (item.m_selected || focused)
        return SUIGridLooks::Selected;
    if (item.m_select_armament)
        return SUIGridLooks::Related;
    if (item.m_select_equipped && g_inv_highlight_equipped)
        return SUIGridLooks::Marked;
    switch (item.view().select_mode)
    {
    case 1: return SUIGridLooks::Selected;
    case 2: return SUIGridLooks::Marked;
    case 3: return SUIGridLooks::Blocked;
    default: return SUIGridLooks::Item;
    }
}

void CUICellContainer::Draw()
{
    // What lies here moves under the list's edges: only what shows is drawn.
    if (const SCellArea visible = VisibleCells(); !visible.Empty())
    {
        m_shown.clear();
        for (int y = visible.y; y < visible.y + visible.rows; ++y)
            for (int x = visible.x; x < visible.x + visible.columns; ++x)
                if (CUICellItem* item = GetCellAt({x, y}).m_item;
                    item && x == std::max(item->m_place.x, visible.x) && y == std::max(item->m_place.y, visible.y))
                    m_shown.push_back(item);

        DrawHighlighter(visible);

        Frect area;
        m_pParentDragDropList->GetClientArea(area);
        UI().PushScissor(area);
        const SUIGridLooks* looks = m_pParentDragDropList->GetGridLooks();
        if (looks)
            DrawShapeCells(visible, *looks);
        else
            DrawTexturedCells(visible);
        for (CUICellItem* item : m_shown)
            item->Paint();
        DrawCellStates(looks ? *looks : SUIGridLooks::Overlays());
        UI().PopScissor();
    }
    DrawBlocker();
}

void CUICellContainer::DrawHighlighter(const SCellArea& visible)
{
    CUIStatic* highlighter = m_pParentDragDropList->GetHighlighter();
    if (!highlighter || !m_pParentDragDropList->Highlighted())
        return;
    if (m_pParentDragDropList->GetVirtualCells())
    {
        draw_moved(*highlighter, {});
        return;
    }
    const Fvector2& spacing = m_pParentDragDropList->GetHighlighterSpacing();
    for (int x = visible.x; x < visible.x + visible.columns; ++x)
        for (int y = visible.y; y < visible.y + visible.rows; ++y)
            draw_moved(*highlighter, {spacing.x * float(x), spacing.y * float(y)});
}

void CUICellContainer::DrawTexturedCells(const SCellArea& visible)
{
    // The four pictures of a cell stand in a row: empty, selected, marked, blocked.
    constexpr float share = 0.25f;
    constexpr float pictures[SUIGridLooks::Count] = {0.f, 0.f, 1.f, 2.f, 3.f, 3.f, 1.f, 0.f, 0.f};
    const SCellArea& drop = m_drop;

    UIQuads quads;
    for (int x = visible.x; x < visible.x + visible.columns; ++x)
    {
        for (int y = visible.y; y < visible.y + visible.rows; ++y)
        {
            CUICellItem* item = GetCellAt({x, y}).m_item;
            SUIGridLooks::Look look = item ? LookOf(*item) : SUIGridLooks::Empty;
            if (!drop.Empty())
                look = drop.Has(x, y) ? SUIGridLooks::Drop : item ? SUIGridLooks::Blocked : SUIGridLooks::Empty;

            const Frect rect = Span({x, y, 1, 1});
            Fvector2 lt, size;
            UI().ClientToScreenScaled(lt, rect.lt.x, rect.lt.y);
            UI().ClientToScreenScaled(size, rect.width(), rect.height());
            const float u = pictures[look] * share;
            quads.Rect({std::floor(lt.x) - 0.5f, std::floor(lt.y) - 0.5f},
                {std::floor(lt.x + size.x) - 0.5f, std::floor(lt.y + size.y) - 0.5f}, {u, 0.f}, {u + share, 1.f},
                m_pParentDragDropList->back_color);
        }
    }
    quads.Draw(hShader, UI().m_currentPointType);
}

void CUICellContainer::DrawShapeCells(const SCellArea& visible, const SUIGridLooks& looks)
{
    const SUIShapeStyle& empty = looks.looks[SUIGridLooks::Empty];
    const float share = is_sign(empty.kind) ? g_item_grid->sign_share : 1.f;
    if (m_pParentDragDropList->GetVirtualCells())
    {
        // One place, whatever its capacity.
        Frect place;
        m_pParentDragDropList->GetClientArea(place);
        place.shrink(place.width() * (1.f - share) * 0.5f, place.height() * (1.f - share) * 0.5f);
        if (m_shown.empty())
            UIShape::Draw(place, empty);
    }
    else if (empty.kind == SUIShapeStyle::Kind::Crosses)
    {
        // One shape for the whole grid.
        SUIShapeStyle grid = empty;
        grid.fraction = float(visible.columns);
        grid.every = float(visible.rows);
        UIShape::Draw(Span(visible), grid);
    }
    else
    {
        m_shape_centres.clear();
        const Fvector2 half{float(m_cellSize.x) * 0.5f, float(m_cellSize.y) * 0.5f};
        for (int x = visible.x; x < visible.x + visible.columns; ++x)
            for (int y = visible.y; y < visible.y + visible.rows; ++y)
                if (GetCellAt({x, y}).Empty())
                    m_shape_centres.push_back(Fvector2(Span({x, y, 1, 1}).lt).add(half));
        UIShape::DrawBatch({float(m_cellSize.x) * share, float(m_cellSize.y) * share}, m_shape_centres, nullptr, empty);
    }

    // One plate under each item, across all of its cells, even those scrolled out of view.
    for (CUICellItem* item : m_shown)
    {
        SUIShapeStyle plate = looks.looks[LookOf(*item)];
        plate.frame = 0;
        UIShape::Draw(PlaceOf(*item), plate);
    }

    if (const SCellArea& drop = m_drop; !drop.Empty())
    {
        Frect place;
        if (m_pParentDragDropList->GetVirtualCells())
            m_pParentDragDropList->GetClientArea(place);
        else
            place = Span(drop);
        UIShape::Draw(place, looks.looks[SUIGridLooks::Drop]);
    }
}

void CUICellContainer::DrawCellStates(const SUIGridLooks& looks)
{
    for (CUICellItem* item : m_shown)
    {
        const u8 state = item->m_state;
        const bool framed = item->m_selected || Focused(*item);
        if (!state && !framed)
            continue;

        const Frect rect = PlaceOf(*item);
        if (state & CUIDragDropListEx::cellDimmed)
            UIShape::Draw(rect, looks.looks[SUIGridLooks::Dim]);
        if (framed)
        {
            const SUIShapeStyle& selected = looks.looks[SUIGridLooks::Selected];
            SUIShapeStyle frame;
            frame.frame = selected.frame;
            frame.frameOut = selected.frameOut;
            UIShape::Draw(rect, frame);
        }
        if (!(state & CUIDragDropListEx::cellPicked))
            continue;

        UIShape::Draw(rect, looks.looks[SUIGridLooks::Picked]);
        const SUIShapeSkin* box = UITheme::Skin("cell_tick");
        const SUIShapeSkin* sign = UITheme::Skin("cell_tick_sign");
        if (!box || !sign)
            continue;
        const float side = g_item_grid->tick, margin = g_item_grid->tick_margin, inset = g_item_grid->tick_inset;
        const float kx = UI().get_current_kx();
        const float right = rect.rb.x - margin * kx, top = rect.lt.y + margin;
        UIShape::Draw(Frect().set(right - side * kx, top, right, top + side), box->looks[SUIShapeSkin::Normal]);
        UIShape::Draw(Frect().set(right - (side - inset) * kx, top + inset, right - inset * kx, top + side - inset),
            sign->looks[SUIShapeSkin::Normal]);
    }
}

// The cells the owner has no right to yet: between the capacity and the most there can be.
void CUICellContainer::DrawBlocker()
{
    CUIStatic* blocker = m_pParentDragDropList->GetBlocker();
    const Ivector2& most = m_pParentDragDropList->MaxCellsCapacity();
    if (!blocker || (!most.x && !most.y) || (most.x <= m_cellsCapacity.x && most.y <= m_cellsCapacity.y))
        return;
    if (m_pParentDragDropList->GetVirtualCells())
    {
        draw_moved(*blocker, {});
        return;
    }

    const Ivector2 from{m_cellsCapacity.x < most.x ? m_cellsCapacity.x : most.x - 1,
        m_cellsCapacity.y < most.y ? m_cellsCapacity.y : most.y - 1};
    const Fvector2& spacing = m_pParentDragDropList->GetBlockerSpacing();
    for (int x = from.x; x < most.x; ++x)
        for (int y = from.y; y < most.y; ++y)
            draw_moved(*blocker, {spacing.x * float(x), spacing.y * float(y)});
}
