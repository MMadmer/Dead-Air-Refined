#pragma once

#include "xrInterface/Model/Inventory.h"
#include "xrInterface/Views/Items/UICellItem.h"

// A thing in a quick slot. The slot remembers a kind of things, not one of them: when the last is gone its picture
// stays, dim, until another comes.
class CUIQuickCellItem final : public CUICellItem
{
    using inherited = CUICellItem;

    u32 m_count{};

    void Dim();

protected:
    void UpdateItemText() override;

public:
    explicit CUIQuickCellItem(const ui::QuickSlotView& slot);

    using inherited::Show;
    void Show(const ui::QuickSlotView& slot);
    [[nodiscard]] bool RunOut() const { return !m_count; }
    [[nodiscard]] const Ivector2& GetGridSize() const override;
    // Two slots never share a cell.
    bool EqualTo(CUICellItem* /*other*/) override { return false; }

    pcstr GetDebugType() override { return "CUIQuickCellItem"; }
};
