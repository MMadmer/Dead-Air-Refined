// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Stage/Screens.h"

// Each stands in Views/<group>/Screens.cpp.
extern const std::span<const SScreen> g_screens_hud;
extern const std::span<const SScreen> g_screens_items;
extern const std::span<const SScreen> g_screens_inventory;
extern const std::span<const SScreen> g_screens_pda;
extern const std::span<const SScreen> g_screens_talk;
extern const std::span<const SScreen> g_screens_menu;
extern const std::span<const SScreen> g_screens_services;
extern const std::span<const SScreen> g_screens_lessons;
extern const std::span<const SScreen> g_screens_debug;
extern const std::span<const SScreen> g_screens_photo;

std::span<const std::span<const SScreen>> Screens()
{
    static const std::span<const SScreen> all[] = { g_screens_hud, g_screens_items, g_screens_inventory, g_screens_pda, g_screens_talk, g_screens_menu, g_screens_services, g_screens_lessons,
        g_screens_debug, g_screens_photo };
    return all;
}
