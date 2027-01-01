// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Stage/Screens.h"

#include "xrInterface/Model/Debug.h"
#include "xrInterface/Views/Debug/UIDebugMenuWnd.h"

namespace
{
// Its tabs are the scripts': without a game two that hold something of everything.
void tell_debug()
{
    ui::Debug& debug = ui::debug();
    debug.tabs.Set([] { return xr_vector<ui::DebugTab>{{"items", "Items"}, {"weather", "Weather"}}; });
    debug.build.Set([](const xr_string&)
    {
        ui::DebugTable table;
        table.categories = {"First", "Second"};
        for (u16 i = 0; i < 40; ++i)
        {
            xr_string name = "Something ";
            name.append(std::to_string(i).c_str());
            table.rows.push_back({.key = name, .name = name, .section = "section", .badge = "3", .note = "small", .sign = "money",
                .on = i % 3 ? std::nullopt : std::optional(i % 2 == 0), .mark = i % 5 ? std::nullopt : std::optional(i % 2 == 0), .category = u16(1 + i % 2)});
        }
        return table;
    });
    debug.describe.Set([](const xr_string&, const xr_string& key)
    {
        return ui::DebugCard{.title = key, .sub = "section", .body = "What it is, in a line or two.", .state = "It is here",
            .weight = 1.5f, .counts = true, .count_max = 50, .quick = {"One", "Two", "Three"}, .quick_now = 1, .buttons = {"Give", "Take", "Show"}};
    });
}

CUIWindow* make_debug_menu()
{
    if (!ui::debug().tabs)
        tell_debug();
    auto* window = xr_new<CUIDebugMenuWnd>();
    if (!window->Init())
        xr_delete(window);
    return window;
}

constexpr SScreen debug_screens[] = {
    {"debug_menu", "ui_debug_menu.xml", make_debug_menu},
};
} // namespace

extern const std::span<const SScreen> g_screens_debug;
const std::span<const SScreen> g_screens_debug{debug_screens};
