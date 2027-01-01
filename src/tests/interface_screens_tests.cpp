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
