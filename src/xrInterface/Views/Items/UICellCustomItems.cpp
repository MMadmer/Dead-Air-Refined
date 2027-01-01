#include "pch.hpp"
#include "xrInterface/Views/Items/UICellCustomItems.h"
#include "xrInterface/Views/Items/ItemCellLook.h"

CUIQuickCellItem::CUIQuickCellItem(const ui::QuickSlotView& slot) : CUICellItem(slot.item), m_count(slot.count)
{
    UpdateItemText();
    Dim();
}

void CUIQuickCellItem::Show(const ui::QuickSlotView& slot)
{
    m_count = slot.count;
    inherited::Show(slot.item);
    UpdateItemText();
    Dim();
}

const Ivector2& CUIQuickCellItem::GetGridSize() const
{
    static constexpr Ivector2 one{1, 1};
    return one;
}

void CUIQuickCellItem::Dim() { SetTextureColor(color_rgba(255, 255, 255, RunOut() ? g_item_cell_look->pale : 255)); }

void CUIQuickCellItem::UpdateItemText() { ShowCount(m_count > 1 ? int(m_count) : 0); }
