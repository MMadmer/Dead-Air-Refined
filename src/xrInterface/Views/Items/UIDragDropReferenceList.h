#pragma once

#include "xrInterface/Model/Inventory.h"
#include "xrInterface/Views/Items/UIDragDropListEx.h"

class CUIXml;

// The quick slots. A slot names a kind of things, so nothing is ever moved here: what is put into a slot only tells it
// the kind (ui::inventory().set_quick), and the list shows what the game remembers.
class CUIDragDropReferenceList final : public CUIDragDropListEx
{
    using inherited = CUIDragDropListEx;

    // The key that uses the slot.
    struct SLabel
    {
        int index;
        CUIStatic* text;
    };
    xr_vector<SLabel> m_labels;
    pcstr m_translation_id{};

    bool HasSlot(int index);
    // The slots a module adds stand in the row of the layout: closer to each other, and smaller once they would touch.
    void Grow(int slots);
    int IndexOf(const Ivector2& cell);
    void Tell(int index, const shared_str& section);

protected:
    SCellArea AreaFor(CUICellItem& cell, const Ivector2& at) override;

public:
    using inherited::Show;
    void Show(std::span<const ui::QuickSlotView> slots);
    void Show(const ui::List<ui::QuickSlotView>& slots);

    // A cell set here tells its kind to the slot and is deleted.
    void SetItem(CUICellItem* itm) override;
    void SetItem(CUICellItem* itm, Fvector2 abs_pos) override;
    void SetItem(CUICellItem* itm, Ivector2 cell_pos) override;
    // The slot is empty after it.
    CUICellItem* RemoveItem(CUICellItem* itm, bool force_root) override;

    void Initialize(pcstr labelSection = nullptr, pcstr translationId = nullptr, CUIXml* uiXml = nullptr);
    void UpdateLabels();
    void Draw() override;

    void OnItemDBClick(CUIWindow* w, void* pData) override;
    void OnItemDrop(CUIWindow* w, void* pData) override;

    pcstr GetDebugType() override { return "CUIDragDropReferenceList"; }
};
