// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Every screen of the table (xrInterface/Stage/Screens.h) without a game behind it, in both formats: it is made of the
// layout the engine ships, nothing of it lies outside the screen, and once drawn it costs nothing until something of it
// changes. The texts, whose table and letters are the game's, are looked at in the game (dar_ui_audit).
#include "xrEngine/stdafx.h"

#include "console.h"
#include "ui_screen.h"

#include "xrInterface/Stage/Audit.h"
#include "xrInterface/Stage/Screens.h"
#include "xrInterface/Views/Inventory/UIActorMenu.h"
#include "xrInterface/Views/Items/UIItemInfo.h"
#include "xrUICore/Paint/UICanvas.h"

namespace
{
// The windows of the game's own layouts, which the sources do not hold, are looked at in the game (dar_ui_audit).
bool ships(const SScreen& screen)
{
    return std::filesystem::exists(tests::shipped_gamedata() / "configs/ui" / screen.layout);
}

template <class Act>
void for_every_screen(Act act)
{
    for (const auto& group : Screens())
        for (const SScreen& screen : group)
            if (ships(screen))
                act(screen);
}

using WindowPtr = std::unique_ptr<CUIWindow, void (*)(CUIWindow*)>;
WindowPtr made(const SScreen& screen)
{
    return { screen.make(), [](CUIWindow* window) { xr_delete(window); } };
}
} // namespace

TEST(interface_screens, every_screen_is_whole_in_both_formats)
{
    tests::start_console();
    size_t screens = 0;
    for (const bool wide : {true, false})
    {
        const tests::Screen stage(1080, wide);
        stage.LayShipped();
        for_every_screen([&](const SScreen& screen)
        {
            ++screens;
            const WindowPtr window = made(screen);
            CHECK(window, "%s", screen.name);
            if (!window)
                return;
            window->Update();
            xr_vector<xr_string> faults;
            AuditWindow(*window, screen.name, faults);
            for (const xr_string& fault : faults)
                CHECK(fault.find("outside the screen") == fault.npos && fault.find("no size") == fault.npos && fault.find("no font") == fault.npos,
                    "%s %s", wide ? "16:9" : "4:3", fault.c_str());
        });
    }
    CHECK(screens > 40, "%zu screens", screens);
}

// One card tells about one thing after another, so what it showed before must leave nothing of its size in the next one.
TEST(interface_screens, a_card_is_as_high_as_what_it_tells_whatever_it_told_before)
{
    tests::start_console();
    const auto weapon = [](const int kinds, const pcstr faults)
    {
        ui::ItemCard card;
        card.item.name = "weapon";
        card.kind = ui::ItemCard::Kind::Weapon;
        for (const pcstr row : {"condition", "reliability", "accuracy", "handling", "damage", "rpm"})
            card.scales.push_back({row, row, 0.58f});
        ui::ItemRounds& rounds = card.rounds.emplace();
        rounds.kinds.resize(kinds);
        rounds.most = 30;
        card.faults = faults;
        card.story = card.text = "what is told of it";
        return card;
    };
    ui::ItemCard suit;
    suit.item.name = "suit";
    suit.kind = ui::ItemCard::Kind::Armour;
    suit.scales.push_back({"condition", "condition", 1.f});
    suit.scales.push_back({"burn_immunity", "burn_immunity", 0.4f});
    suit.story = suit.text = "what is told of it";
    ui::ItemCard food;
    food.item.name = "food";
    food.facts.push_back({"boost_satiety", "boost_satiety", 0.2f, ui::Tone::Good});
    food.story = food.text = "what is told of it";

    const ui::ItemCard cards[] = {weapon(1, ""),
        weapon(12, "one fault of the weapon, another fault of the weapon, one more fault of the weapon, and the last of them"),
        weapon(2, "one fault"), suit, food};
    for (const bool wide : {true, false})
    {
        const tests::Screen stage(1080, wide);
        stage.LayShipped();
        CUIItemInfo window;
        CHECK(window.InitItemInfo("actor_menu_item.xml"));

        float first[std::size(cards)]{};
        for (int round = 0; round < 3; ++round)
        {
            for (size_t i = 0; i < std::size(cards); ++i)
            {
                window.Show(cards[i], 12300, i % 2 ? "st_no_trade_tip_1" : nullptr);
                window.Update();
                if (!round)
                    first[i] = window.GetHeight();
                CHECK(fsimilar(window.GetHeight(), first[i], 0.01f), "%s, card %zu: %.2f and then %.2f", wide ? "16:9" : "4:3", i, first[i],
                    window.GetHeight());
            }
        }
        CHECK(first[0] < first[1] && first[0] < UI_BASE_HEIGHT * 0.5f, "%.2f and %.2f", first[0], first[1]);
        CUIItemInfo alone;
        CHECK(alone.InitItemInfo("actor_menu_item.xml"));
        alone.Show(cards[2], 12300);
        alone.Update();
        CHECK(fsimilar(alone.GetHeight(), first[2], 0.01f), "%.2f alone, %.2f after the others", alone.GetHeight(), first[2]);
    }
}

TEST(interface_screens, a_thing_of_the_belt_is_dragged_to_its_place_as_well)
{
    for (const EDDListType to : {iActorSlot, iActorBag, iActorBelt, iActorTrade, iDeadBodyBag, iTrashSlot})
        CHECK(CUIActorMenu::AllowItemDrops(iActorBelt, to), "list %d", int(to));
    for (const EDDListType to : {iQuickSlot, iPartnerTrade, iPartnerTradeBag})
        CHECK(!CUIActorMenu::AllowItemDrops(iActorBelt, to), "list %d", int(to));
}

TEST(interface_screens, a_screen_nothing_changes_in_is_not_drawn_again)
{
    tests::start_console();
    const tests::Screen stage(1440);
    stage.LayShipped();
    const u32 frame = Device.dwFrame;
    for_every_screen([&](const SScreen& screen)
    {
        const WindowPtr window = made(screen);
        if (!window)
            return;
        UISurface surface;
        // What is made in the first frames, a picture or a letter, may take a few.
        for (int i = 0; i < 4; ++i)
        {
            ++Device.dwFrame;
            UICanvas::Begin();
            window->Update();
            surface.Show(*window);
        }
        for (int i = 0; i < 3; ++i)
        {
            ++Device.dwFrame;
            UICanvas::Begin();
            window->Update();
            CHECK(!surface.Show(*window), "%s", screen.name);
        }
    });
    Device.dwFrame = frame;
}
