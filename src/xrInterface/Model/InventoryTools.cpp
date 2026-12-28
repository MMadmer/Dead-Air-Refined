// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Model/InventoryTools.h"

u32 g_inventory_sort = u32(EInventorySort::Default);
u32 g_inventory_hotkeys_panel = 0;

ui::InventoryTools& ui::inventory_tools()
{
    static InventoryTools made;
    return made;
}

EInventorySort inventory_tools::sort_mode()
{
    return g_inventory_sort < u32(EInventorySort::Count) ? EInventorySort(g_inventory_sort) : EInventorySort::Default;
}

void inventory_tools::set_sort_mode(EInventorySort mode) { g_inventory_sort = u32(mode); }

pcstr inventory_tools::sort_mode_caption(EInventorySort mode)
{
    constexpr pcstr captions[] = {"st_da_inv_order_default", "st_da_inv_order_type", "st_da_inv_order_name",
        "st_da_inv_order_weight", "st_da_inv_order_price", "st_da_inv_order_condition"};
    static_assert(std::size(captions) == size_t(EInventorySort::Count));
    return captions[mode < EInventorySort::Count ? size_t(mode) : 0];
}

void inventory_tools::sort_items(xr_vector<ui::ItemView>& items)
{
    using Item = ui::ItemView;
    const auto usual = [](const Item& a, const Item& b)
    {
        if (a.size.x != b.size.x)
            return a.size.x > b.size.x;
        if (a.size.y != b.size.y)
            return a.size.y > b.size.y;
        if (const int order = xr_strcmp(a.section, b.section))
            return order < 0;
        return a.id > b.id;
    };
    const auto by = [&](auto before)
    {
        std::ranges::stable_sort(items,
            [&](const Item& a, const Item& b) { return before(a, b) || (!before(b, a) && usual(a, b)); });
    };
    // What does not wear is as good as new.
    const auto kept = [](const Item& item) { return item.condition < 0.f ? 1.f : item.condition; };

    switch (sort_mode())
    {
    case EInventorySort::Type: by([](const Item& a, const Item& b) { return a.category < b.category; }); break;
    case EInventorySort::Name: by([](const Item& a, const Item& b) { return xr_strcmp(a.name, b.name) < 0; }); break;
    case EInventorySort::Weight: by([](const Item& a, const Item& b) { return a.weight > b.weight; }); break;
    case EInventorySort::Price: by([](const Item& a, const Item& b) { return a.price > b.price; }); break;
    case EInventorySort::Condition: by([&](const Item& a, const Item& b) { return kept(a) > kept(b); }); break;
    default: std::ranges::stable_sort(items, usual); break;
    }
}
