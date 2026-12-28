// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Model/ItemDetails.h"
#include "xrUICore/Windows/UIWindow.h"

class CUIConditionParams;
class CUIFrameWindow;
class CUIItemFacts;
class CUIItemIcon;
class CUIItemStory;
class CUIOutfitInfo;
class CUIScrollView;
class CUIStatic;
class CUIWpnParams;

// The card of a thing: its name, weight and price, what it is worth as scales and numbers, what is told of it. Which parts
// it has is the layout's choice: a part without its node is not shown. It is as high as what it tells; what the screen does
// not hold scrolls.
class CUIItemInfo final : public CUIWindow
{
    using inherited = CUIWindow;

public:
    CUIItemInfo();
    ~CUIItemInfo() override;

    // False: the layout is empty.
    bool InitItemInfo(pcstr xml_name);

    using inherited::Show;
    // compare: the thing it is measured against; price: none is u32(-1); trade_tip: the id of a string, why it is not
    // traded; pile: all that lies in one cell with it, their weight is told together.
    void Show(u16 id, u16 compare = ui::ItemView::NoObject, u32 price = u32(-1), pcstr trade_tip = nullptr, std::span<const u16> pile = {});
    // A thing that is not in the game, by its section.
    void Show(const shared_str& section);
    void Show(const ui::ItemCard& card, u32 price = u32(-1), pcstr trade_tip = nullptr);
    void Show(pcstr) = delete; // it would be taken for true
    void Hide();

    // The number of the thing; NoObject: none is shown, or one that is not in the game.
    [[nodiscard]] u16 shown() const { return IsShown() ? m_id : ui::ItemView::NoObject; }

    // The same thing as if nothing of it were worn, measured against what it is now.
    void SetPristine(bool pristine);
    // How high the card may be at the most; by default the whole screen but its margins.
    void LimitHeight(float most) { m_height_most = most; }
    // By a step of the right stick or the wheel. False: there is nowhere to go.
    bool Scroll(int way);

    void Update() override;

    pcstr GetDebugType() override { return "CUIItemInfo"; }

    u32 delay{500}; // how long the cursor stands on a cell before the card comes, in milliseconds

private:
    void Ask();
    void Fill(const ui::ItemCard& card);
    // Returns where the list begins; `wider`: than the layout has it.
    float ShowHead(const ui::ItemCard& card, float wider);

    CUIFrameWindow* m_background{};
    CUIStatic *m_name{}, *m_weight{}, *m_weight_sign{}, *m_cost{}, *m_tip{};
    CUIItemIcon* m_picture{};
    CUIScrollView* m_list{};

    // The parts of the list: they are in it only while they have something to tell.
    std::unique_ptr<CUIStatic> m_text;
    std::unique_ptr<CUIConditionParams> m_condition;
    std::unique_ptr<CUIWpnParams> m_weapon;
    std::unique_ptr<CUIOutfitInfo> m_armour;
    std::unique_ptr<CUIItemFacts> m_worth, m_effect, m_upgrades;
    std::unique_ptr<CUIItemStory> m_story;

    float m_width{}, m_name_width{}, m_list_width{}, m_weight_y{}; // of the layout
    float m_part_gap{}, m_sign_gap{}, m_bottom{}, m_least{}, m_height_most{};
    bool m_follow_name{}; // the weight and the price stand under the name
    bool m_in_row{}; // they stand in its line, and under it when the line is short
    bool m_fits{}; // as high as what is in it

    u16 m_id{ui::ItemView::NoObject}, m_compare{ui::ItemView::NoObject};
    u32 m_price{u32(-1)};
    shared_str m_trade_tip;
    xr_vector<u16> m_pile;
    bool m_pristine{};
    u32 m_state{};
};
