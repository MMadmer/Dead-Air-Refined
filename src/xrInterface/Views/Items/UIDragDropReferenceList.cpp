#include "pch.hpp"
#include "xrInterface/Views/Items/UIDragDropReferenceList.h"
#include "xrInterface/Views/Items/UICellCustomItems.h"
#include "xrInterface/Views/Kit/UIHelper.h"

#include "Common/object_broker.h"
#include "xrCore/Tuning.h"
#include "xrEngine/AddedActions.h"
#include "xrUICore/Static/UIPadGlyph.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
// configs\engine\item_grid.ltx
struct QuickRow
{
    int least_gap;
    u32 key_letters;

    void Read(const Tuning::Section& in)
    {
        in(least_gap, "least_gap");
        in(key_letters, "key_letters");
    }
};
const Tuning::Table<QuickRow> g_quick_row{"engine_item_grid_quick"};
} // namespace

void CUIDragDropReferenceList::Initialize(pcstr labelSection /*= nullptr*/, pcstr translationId /*= nullptr*/,
    CUIXml* uiXml /*= nullptr*/)
{
    R_ASSERT((labelSection && uiXml && translationId) || (!labelSection && !uiXml && !translationId)); // all or nothing
    m_translation_id = translationId;
    if (!labelSection)
        return;

    // The layout tells their places on the screen.
    Fvector2 own;
    GetAbsolutePos(own);
    const Ivector2& capacity = CellsCapacity();
    const int placed = capacity.x * capacity.y;
    int slots = placed;
    while (placed >= int(AddedActions::OwnQuickSlots) && QuickUseAction(size_t(slots)) != kNOTBINDED)
        ++slots;
    for (int i = 0; i < slots; ++i)
    {
        string32 name;
        xr_sprintf(name, labelSection, std::min(i, placed - 1) + 1);
        CUIStatic* label = UIHelper::CreateStatic(*uiXml, name, this, false);
        if (!label)
            continue;
        const Fvector2 at = label->GetWndPos();
        label->SetWndPos({at.x - own.x, at.y - own.y});
        m_labels.push_back({i, label});
    }
}

bool CUIDragDropReferenceList::HasSlot(const int index)
{
    const Ivector2& capacity = CellsCapacity();
    return index < capacity.x * capacity.y;
}

void CUIDragDropReferenceList::Grow(const int slots)
{
    const Ivector2 cells = CellsCapacity(), size = CellSize(), gap = CellsSpacing();
    if (slots <= std::max(cells.x * cells.y, int(AddedActions::OwnQuickSlots)) || cells.y != 1)
        return;
    const int was = size.x + gap.x, step = was * cells.x / slots;
    const int side = std::min(size.x, step - g_quick_row->least_gap);
    if (side <= 0)
        return;
    const int height = size.y * side / size.x;
    SetCellSize({side, height});
    SetCellsSpacing({step - side, gap.y});
    SetStartCellsCapacity({slots, 1});

    // The row begins half a gap before its first cell.
    const float share = float(step) / float(was);
    const Fvector2 place = GetWndPos();
    const Fvector2 moved{float(step - side - gap.x) * 0.5f, float(size.y - height) * 0.5f};
    SetWndPos({place.x + moved.x, place.y + moved.y});
    SetWndSize({float(step * slots - (step - side)), GetHeight()});

    const float edge = float(gap.x) * -0.5f; // as the layout has it from the first cell
    const auto placed_at = [&](const Fvector2& at) { return Fvector2{edge + (at.x - edge) * share - moved.x, at.y - moved.y}; };
    if (const auto first = std::ranges::find(m_labels, 0, &SLabel::index); first != m_labels.end())
    {
        const Fvector2 at = placed_at(first->text->GetWndPos());
        for (const auto& [index, label] : m_labels)
            label->SetWndPos({at.x + float(step * index), at.y});
    }
    if (m_highlighter)
    {
        m_highlighter->SetWndPos(placed_at(m_highlighter->GetWndPos()));
        m_highlighter->SetWidth(m_highlighter->GetWidth() * share);
        SpaceHighlighter({GetHighlighterSpacing().x * share, GetHighlighterSpacing().y});
    }
}

int CUIDragDropReferenceList::IndexOf(const Ivector2& cell)
{
    return m_container->ValidCell(cell) ? CellsCapacity().x * cell.y + cell.x : -1;
}

void CUIDragDropReferenceList::Tell(int index, const shared_str& section)
{
    if (index >= 0)
        ui::inventory().set_quick(u8(index), section);
}

// Whatever its size, a thing takes one slot, and an occupied one as well.
SCellArea CUIDragDropReferenceList::AreaFor(CUICellItem& /*cell*/, const Ivector2& at)
{
    return m_container->ValidCell(at) ? SCellArea{at.x, at.y, 1, 1} : SCellArea{};
}

void CUIDragDropReferenceList::Show(std::span<const ui::QuickSlotView> slots)
{
    Grow(int(slots.size()));
    const Ivector2 capacity = CellsCapacity();
    for (int index = 0; index < capacity.x * capacity.y; ++index)
    {
        const Ivector2 at{index % capacity.x, index / capacity.x};
        auto* cell = static_cast<CUIQuickCellItem*>(GetCellAt(at).m_item);
        const auto slot = std::ranges::find(slots, u8(index), &ui::QuickSlotView::index);
        if (slot != slots.end() && slot->section.size())
        {
            if (cell)
                cell->Show(*slot);
            else
                Place(xr_new<CUIQuickCellItem>(*slot), at);
            continue;
        }
        if (!cell)
            continue;

        if (m_drag_item && m_drag_item->ParentItem() == cell)
            DestroyDragItem();
        if (m_selected_item == cell)
            m_selected_item = nullptr;
        CUICellItem* gone = inherited::RemoveItem(cell, true);
        delete_data(gone);
    }
}

void CUIDragDropReferenceList::Show(const ui::List<ui::QuickSlotView>& slots)
{
    xr_vector<ui::QuickSlotView> given;
    given.reserve(slots.Size());
    for (const auto& row : slots.Rows())
        given.push_back(row.value);
    Show(std::span<const ui::QuickSlotView>(given));
}

void CUIDragDropReferenceList::SetItem(CUICellItem* itm)
{
    const Ivector2 capacity = CellsCapacity();
    for (int index = 0; index < capacity.x * capacity.y; ++index)
    {
        const Ivector2 at{index % capacity.x, index / capacity.x};
        if (!GetCellAt(at).Empty())
            continue;
        SetItem(itm, at);
        return;
    }
    delete_data(itm);
}

void CUIDragDropReferenceList::SetItem(CUICellItem* itm, Fvector2 abs_pos) { SetItem(itm, PickCell(abs_pos)); }

void CUIDragDropReferenceList::SetItem(CUICellItem* itm, Ivector2 cell_pos)
{
    Tell(IndexOf(cell_pos), itm->view().section);
    delete_data(itm);
}

CUICellItem* CUIDragDropReferenceList::RemoveItem(CUICellItem* itm, bool force_root)
{
    Tell(IndexOf(itm->m_place), {});
    return inherited::RemoveItem(itm, force_root);
}

void CUIDragDropReferenceList::UpdateLabels()
{
    if (!m_translation_id)
        return;
    for (const auto& [index, label] : m_labels)
    {
        // The first key of the action, in a few letters.
        xr_string key = UIHelper::QuickSlotKey(size_t(index), m_translation_id).c_str();
        key.resize(std::min(key.find(','), std::min<size_t>(key.size(), g_quick_row->key_letters)));
        label->SetText(key.c_str());
    }
}

void CUIDragDropReferenceList::Draw()
{
    const bool pad = UIPadGlyph::InUse();
    for (const SLabel& label : m_labels)
        label.text->SetVisible(!pad && HasSlot(label.index));
    inherited::Draw();
    if (!pad)
        return;
    for (const auto& [index, label] : m_labels)
    {
        if (!HasSlot(index))
            break;
        UIPadGlyph::DrawInPlaceOf(*label, GetActionDik(QuickUseAction(size_t(index)), 2));
    }
}

void CUIDragDropReferenceList::OnItemDBClick(CUIWindow* w, void* pData)
{
    OnItemSelected(w, pData);
    DestroyDragItem();
    Tell(IndexOf(static_cast<CUICellItem*>(w)->m_place), {});
}

// Within the list two slots change their kinds; carried away, a slot is empty.
void CUIDragDropReferenceList::OnItemDrop(CUIWindow* w, void* pData)
{
    OnItemSelected(w, pData);
    CUICellItem* itm = smart_cast<CUICellItem*>(w);

    if (m_f_item_drop && m_f_item_drop(itm))
    {
        DestroyDragItem();
        return;
    }

    const CUIDragDropListEx* const to_list = m_drag_item ? m_drag_item->BackList() : nullptr;
    const int from = IndexOf(itm->m_place);
    const int to = IndexOf(PickCell(GetDragItemPosition()));
    const shared_str moved = itm->view().section;
    const CUICellItem* const there = to < 0 ? nullptr : GetCellIdx(size_t(to)).m_item;
    const shared_str replaced = there ? there->view().section : shared_str{};
    DestroyDragItem();

    if (to_list == this)
    {
        if (to < 0 || to == from)
            return;
        Tell(to, moved);
        Tell(from, replaced);
    }
    else if (to_list)
        Tell(from, {});
}
