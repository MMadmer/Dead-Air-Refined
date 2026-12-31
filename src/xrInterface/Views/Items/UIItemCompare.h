// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Model/ItemDetails.h"
#include "xrInterface/Stage/UIDialogWnd.h"

class CUICompareRow;
class CUIItemIcon;
class CUIScrollView;
class CUIShape;
class CUIStatic;
class CUITabControl;
struct SCompareLooks;

// Things of one kind side by side (ui::comparison()): a column for each, the best one lit, and a scale for every property
// that counts for the purpose and tells them apart. The row under the focus tells its numbers in place of its scales. The
// window is the node compare_window of the layout of the inventory, or of actor_menu_compare.xml when that has none.
class CUIItemCompare final : public CUIDialogWnd
{
    using inherited = CUIDialogWnd;

public:
    CUIItemCompare();
    ~CUIItemCompare() override;

    // False: no layout has the window.
    bool Init(CUIXml& menu_xml);
    // Opens over whatever is on top and closes by itself when fewer than two of the things are left.
    void Open(std::span<const u16> things);
    void Close() { HideDialog(); }

    void Update() override;
    bool OnMouseAction(float x, float y, EUIMessages mouse_action) override;
    bool OnKeyboardAction(int dik, EUIMessages keyboard_action) override;
    void SendMessage(CUIWindow* window, s16 msg, void* data = nullptr) override;
    CUIWindow* PadEntry() override;

    pcstr GetDebugType() override { return "CUIItemCompare"; }

private:
    // What stretches or moves when the window is not of the size the layout draws.
    struct SPiece
    {
        CUIWindow* window;
        Frect place;
        bool wide, high, right, low;
    };
    struct SColumn
    {
        CUIItemIcon* icon;
        CUIStatic* name;
        CUIShape* score;
        CUIStatic* points; // the score in figures
    };

    void InitFrom(CUIXml& xml);
    void AddPiece(CUIXml& xml, pcstr path, size_t index, CUIWindow* window);
    void Arrange();
    SColumn& ColumnAt(size_t index);
    CUICompareRow& RowAt(size_t index);

    std::unique_ptr<SCompareLooks> m_looks;
    CUIWindow* m_board{};
    CUITabControl* m_tabs{};
    CUIScrollView* m_list{};
    CUIShape* m_winner{};
    xr_vector<SPiece> m_pieces;
    xr_vector<SColumn> m_columns;
    xr_vector<CUICompareRow*> m_rows;

    Frect m_board_place{}, m_list_place{}; // of the layout
    u32 m_seen_rows{};
    float m_cell{}; // how high a cell of a picture is at the most
    float m_width_most{}, m_column_least{}, m_label_least{}, m_label_gap{};
    ui::Binder m_binder;
};
