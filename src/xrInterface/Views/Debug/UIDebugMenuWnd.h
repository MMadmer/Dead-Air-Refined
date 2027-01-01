// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrInterface/Model/Debug.h"
#include "xrInterface/Stage/UIDialogWnd.h"

class CUI3tButton;
class CUIDebugList;
class CUIDebugPlace;
class CUIDebugThings;
class CUIDebugToggle;
class CUIEditBox;
class CUIItemIcon;
class CUIScrollView;
class CUIStatic;
class CUITabControl;
class CUIXml;

// The debug menu (docs/dead-air/DEBUG_MENU.md): a window beside the running game with a tab per kind of thing - items,
// characters, teleport, the player, the world, the story, what is near, sets of equipment and whatever modules add.
// Every tab has the same three panes: its categories, the list of its rows with a search over their game and internal
// names, and the card of the chosen row with its count, a two-way choice and up to three buttons. What a tab lists and
// what its buttons do is the script's (ui::debug()).
class CUIDebugMenuWnd final : public CUIDialogWnd
{
    using inherited = CUIDialogWnd;

public:
    CUIDebugMenuWnd();
    ~CUIDebugMenuWnd() override;

    // False: there is no layout, or no script gives a tab.
    bool Init();

    void Show(bool status) override;
    void Update() override;
    void SendMessage(CUIWindow* window, s16 message, void* data) override;
    bool OnKeyboardAction(int dik, EUIMessages keyboard_action) override;
    bool TakesAllInput() const override { return true; }
    CUIWindow* PadEntry() override;

    pcstr GetDebugType() override { return "CUIDebugMenuWnd"; }

    // For QA (dar_debug_menu_do), run by the open window on its next frame: "tab <id>", "category <n>" (0: all),
    // "search <text>", "pick <n>" (the n-th row shown, from 0) or "pick_key <key>", "count <n>", "choice <1|2>",
    // "press <primary|second|third|quick1..4|mark>", "state" (the window's state to the log).
    static void Command(pcstr command);

    // Of the rows of the list.
    void OnRowClicked(size_t shown, bool twice);
    void OnRowMarked(size_t shown);
    void OnListScrolled();

private:
    static constexpr size_t None = size_t(-1);

    struct Entry
    {
        ui::DebugRow row;
        std::u32string folded_name, low_section; // for the search
    };
    struct Tab
    {
        xr_string id;
        bool built{};
        bool all{true};
        xr_vector<xr_string> categories;
        xr_vector<Entry> entries;
        size_t category{}; // 0: all of them, where the tab has it
        xr_string query;
        xr_vector<u32> shown; // entries of the list, the best first
        size_t top{};         // the first row in sight
        xr_string chosen_key;
        size_t chosen{None}; // of the entries
        ui::DebugCard card;
        bool carded{};
        int count{1};
        int choice{};
        ui::DebugAnswer answer;
        u32 answered_until{};
    };

    void MakeTabs();
    void MakeCard(CUIXml& xml);
    void BuildTab(Tab& tab);
    void LayTabs();
    void SetTab(size_t index);
    void LayCategories();
    void SetCategory(size_t index);
    void Refilter(bool keep_top);
    void ShowRows();
    void Choose(size_t entry, bool scroll_to);
    void MoveChoice(int step);
    void Describe();
    void ShowCard();
    void ShowCardPicture(float& y, float bottom);
    void ShowBody(float y, float bottom);
    void Act(int press);
    void SetCount(int count);
    void StepCount(int way);
    void SetSide(int side);
    void Run(pcstr command);
    void LogState() const;

    Tab* Current() { return m_tab < m_tabs.size() ? &m_tabs[m_tab] : nullptr; }

    std::unique_ptr<CUIXml> m_xml;
    xr_vector<Tab> m_tabs;
    size_t m_tab{};

    CUITabControl* m_tab_row{};
    CUI3tButton* m_close{};
    CUIScrollView* m_categories{};
    xr_vector<CUIDebugToggle*> m_category_rows;
    CUIEditBox* m_search{};
    CUI3tButton* m_search_clear{};
    CUIDebugList* m_list{};
    CUIStatic* m_list_status{};

    // The card. The places of its pictures are those of the layout.
    struct CardParts
    {
        CUIWindow* all{};
        CUIItemIcon* picture{};
        CUIStatic* face{};
        CUIDebugPlace* place{};
        CUIStatic *title{}, *title_small{}, *weight{}, *packs{}, *sub{}, *state{}, *ammo{};
        CUIWindow *rule{}, *foot{};
        CUIScrollView* body{};
        CUIStatic *said{}, *refused{};
        CUIDebugToggle* side[2]{};
        CUI3tButton *minus{}, *plus{};
        CUIEditBox* count{};
        CUI3tButton* buttons[3]{};
        CUIDebugToggle* quick[ui::debug_press::quick_most]{};
        Frect picture_box{}, face_box{}, place_box{};
        float largest_cell{}, gap{};
    } m_card;
    xr_string m_count_shown;
};
