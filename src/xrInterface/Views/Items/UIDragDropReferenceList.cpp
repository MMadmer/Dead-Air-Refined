#include "pch.hpp"
#include "xrInterface/Views/Items/UIDragDropReferenceList.h"
#include "xrInterface/Views/Items/UICellCustomItems.h"
#include "xrInterface/Views/Kit/UIHelper.h"

#include "Common/object_broker.h"
#include "xrUICore/Static/UIPadGlyph.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/XML/xrUIXmlParser.h"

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
    for (int i = 0; i < capacity.x * capacity.y; ++i)
    {
        string32 name;
        xr_sprintf(name, labelSection, i + 1);
        CUIStatic* label = UIHelper::CreateStatic(*uiXml, name, this, false);
        if (!label)
            continue;
        const Fvector2 at = label->GetWndPos();
        label->SetWndPos({at.x - own.x, at.y - own.y});
        m_labels.push_back({i, label});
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
        string32 name;
        xr_sprintf(name, m_translation_id, index + 1);
        // The first key of the action, in two or three letters.
        xr_string key = StringTable().translate(name).c_str();
        key.resize(std::min(key.find(','), std::min<size_t>(key.size(), 3)));
        label->SetText(key.c_str());
    }
}

void CUIDragDropReferenceList::Draw()
{
    const bool pad = UIPadGlyph::InUse();
    for (const SLabel& label : m_labels)
        label.text->SetVisible(!pad);
    inherited::Draw();
    if (!pad)
        return;
    for (const auto& [index, label] : m_labels)
        UIPadGlyph::DrawInPlaceOf(*label, GetActionDik(EGameActions(kQUICK_USE_1 + index), 2));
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
