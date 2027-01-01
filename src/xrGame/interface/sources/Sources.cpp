// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "interface/sources/Sources.h"

namespace sources
{
namespace
{
struct SSource
{
    void (*attach)();
    void (*detach)();
};
// The menu is not here: it is up without a game and is attached by CMainMenu.
constexpr SSource all[] = {
    {attach_hud, detach_hud},
    {attach_wheel, detach_wheel},
    {attach_items, detach_items},
    {attach_item_details, detach_item_details},
    {attach_inventory, detach_inventory},
    {attach_container, detach_container},
    {attach_inventory_tools, detach_inventory_tools},
    {attach_workshop, detach_workshop},
    {attach_map, detach_map},
    {attach_pda, detach_pda},
    {attach_pda_pages, detach_pda_pages},
    {attach_talk, detach_talk},
    {attach_lessons, detach_lessons},
    {attach_debug, detach_debug},
    {attach_photo, detach_photo},
};
} // namespace

void attach()
{
    for (const SSource& source : all)
        source.attach();
}

void detach()
{
    for (auto it = std::rbegin(all); it != std::rend(all); ++it)
        it->detach();
}
} // namespace sources
