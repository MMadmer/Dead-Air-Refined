// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrInterface/Model/InventoryTools.h"
#include "xrUICore/Windows/UIWindow.h"

class CUIComboBox;
class CUIDragDropListEx;
class CUIToolButton;
class CUIXml;

// The row over a grid of the actor menu: the order things lie in, the kinds that are shown, and at the right end the
// acts of the window and of mods. Its looks are actor_menu_tools.xml.
class CUIInventoryToolbar final : public CUIWindow
{
    using inherited = CUIWindow;

public:
    CUIInventoryToolbar(EInventoryPane pane, CUIDragDropListEx* list);

    // Takes its place over the grid: the free one above it and, when that is too little, whole rows of cells. False
    // leaves the grid untouched.
    bool Init(CUIXml& xml);
    void Draw() override;

    void SetActiveFilter(EItemCategory category);
    // The upgrade window filters its bag but does not sort it.
    void ShowSort(bool show);
    // The same buttons in a narrow place: rows from its left edge, the filters and then the acts. None: back over the
    // grid.
    void Fold(const std::optional<Frect>& place);
    // The bumpers of the gamepad turn the filters of this row: their signs stand at both ends of them.
    void SetTurned(bool turned);

    EInventoryPane Pane() const { return m_pane; }
    CUIDragDropListEx* List() const { return m_list; }
    CUIToolButton* SortButton() const { return m_sort; }
    CUIToolButton* FilterButton(EItemCategory category) const { return m_filters[size_t(category)]; }

    // The list of orders: the menu hears LIST_ITEM_SELECT.
    CUIComboBox* SortModeCombo() const { return m_mode; }
    bool SortModesShown() const;
    void CloseSortModes();
    // the choice marked follows the current order, one set from the console too
    void SyncSortMode();

    // The buttons at the right end of the row: <action action="..." glyph="..." hint="..."/> nodes, the action one a
    // hotkey could run (toggle_panel, compare, clear_picks, script:...).
    struct SAction
    {
        CUIToolButton* button{};
        CUIToolButton* instead_of{}; // it stands in the place of this one while it can be pressed
        shared_str action;
        Fvector2 at{}; // in the row over the grid
    };
    const xr_vector<SAction>& Actions() const { return m_actions; }
    // the action of one of these buttons, or null
    const shared_str* ActionOf(const CUIWindow* button) const;
    void EnableAction(pcstr action, bool enable);
    // lit while what the action opened is open
    void CheckAction(pcstr action, bool on);

    pcstr GetDebugType() override { return "CUIInventoryToolbar"; }

private:
    struct SActionNode
    {
        shared_str action, glyph, hint, instead_of;
    };
    xr_vector<SActionNode> ReadActions(CUIXml& xml) const;
    CUIToolButton* AddButton(CUIXml& xml, pcstr glyph, pcstr hint);
    void InitSortModes(CUIXml& xml, const Fvector2& size);
    void Arrange();

    EInventoryPane m_pane;
    CUIDragDropListEx* m_list;
    CUIToolButton* m_sort{};
    CUIToolButton* m_filters[size_t(EItemCategory::Count)]{};
    CUIComboBox* m_mode{};
    xr_vector<SAction> m_actions;

    // Squares of the layout's units: the width of the screen is counted in when a thing is placed.
    float m_size{};
    float m_step{};
    float m_filters_at{}; // with the order beside them
    float m_filters_width{};
    float m_sign{};
    float m_sign_gap{};

    std::optional<Frect> m_fold;
    Frect m_row{}; // the place over the grid
    bool m_sort_shown{true};
    bool m_turned{};
    EInventorySort m_synced_mode{EInventorySort::Count};
    shared_str m_mode_hint;
};
