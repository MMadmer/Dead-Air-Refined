// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Model/PdaPages.h"
#include "xrInterface/Views/Pda/UIPdaPage.h"
#include "xrInterface/Views/Pda/UIRows.h"
#include "xrUICore/Callbacks/UIWndCallback.h"
#include "xrUICore/XML/xrUIXmlParser.h"

class CUI3tButton;
class CUICheckButton;
class CUICompanionSheet;
class CUIOrdersSheet;

// A faction: what it thinks of the player and of every other one.
class CUIFactionRow final : public CUIRow
{
public:
    CUIFactionRow() : CUIRow("CUIFactionRow") {}

    void Init(CUIXml& xml, pcstr path);
    // `count` columns of cells from `first` to the end of the row.
    void Lay(float width, float first, size_t count);
    using CUIWindow::Show;
    void Show(const ui::FactionView& faction, bool numbers);
    // -1: the cursor is on none of the cells.
    [[nodiscard]] int ColumnUnderCursor() const;
    pcstr GetDebugType() override { return "CUIFactionRow"; }

private:
    struct Cell
    {
        CUIShape* sign;
        CUIStatic* number;
    };

    CUIXml* m_xml{};
    shared_str m_path;
    CUIStatic* m_sign{};
    CUIStatic* m_name{};
    CUIStatic* m_player{};
    CUIStatic* m_self{}; // the faded sign where the faction meets itself
    xr_vector<Cell> m_cells;
    float m_first{}, m_column{};
    Fvector2 m_mark{}; // the size of a sign
};

// The page of the relations: the factions above, the companions of the player below.
class CUIRelationsWnd final : public CUIPdaPage, public CUIWndCallback
{
    using inherited = CUIPdaPage;

public:
    CUIRelationsWnd() : CUIPdaPage("CUIRelationsWnd") {}

    bool Init();
    void Update() override;
    void SendMessage(CUIWindow* pWnd, s16 msg, void* pData) override;
    bool OnMouseDown(int mouse_btn) override;
    pcstr GetDebugType() override { return "CUIRelationsWnd"; }

private:
    xr_vector<SInputRow> Inputs() override;
    void Opened() override;
    void InitTable();
    void InitCompanions();
    void ShowFactions();
    void ShowCompanions();
    void ShowCompanion(CUIWindow& row, int number);
    void ShowSheet();
    // What stands under the cursor in the table, in words.
    void ShowMeaning();
    void OpenOrdersToAll();
    void OnNumbers(CUIWindow*, void*);
    void OnAll(CUIWindow*, void*);
    void OnByItself(CUIWindow*, void*);

    CUIXml m_xml;
    ui::Binder m_binder;

    CUIWindow* m_content{}; // all but the sheets: nothing of it answers under the orders
    CUIWindow* m_table{};
    CUIStatic* m_portrait{};
    CUIRows* m_factions{};
    xr_vector<CUIStatic*> m_heads; // the signs over the columns
    float m_first{};               // where the columns begin
    CUICheckButton* m_numbers{};

    CUIRows* m_companions{};
    float m_card{};          // the least width of a card
    xr_vector<u32> m_squads; // in the order of their colours
    CUI3tButton* m_all{};
    CUICheckButton* m_by_itself{};
    CUICompanionSheet* m_sheet{};
    CUIOrdersSheet* m_orders{};
    int m_told{-1}; // whom the sheet is about
    CUIPdaHint* m_hint{};
    std::pair<int, int> m_meant{-1, -1}; // the row and the column the hint is about; the row of the heads is -1
};
