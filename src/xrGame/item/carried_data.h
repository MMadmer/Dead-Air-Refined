// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The data of what owners have on them that more than one file asks for (docs/dead-air/DATA.md).
#pragma once

#include "xrCore/Tuning.h"

struct CarriedItems
{
    shared_str bolt, pda, trade_section; // sections
    shared_str beast_community;
    float bare_power_loss;

    void Read(const Tuning::Section& in)
    {
        in(bolt, "bolt");
        in(pda, "pda");
        in(trade_section, "trade_section");
        in(beast_community, "beast_community");
        in(bare_power_loss, "bare_power_loss");
    }
};
inline const Tuning::Table<CarriedItems> g_carried_items{"engine_carried_items"};

// configs\engine\inventory.ltx: what [inventory] does not say.
struct InventoryUsualData
{
    float worn_weight;
    u32 max_belt;

    void Read(const Tuning::Section& in)
    {
        in(worn_weight, "worn_weight", 0.f, 1.f);
        in(max_belt, "max_belt");
    }
};
inline const Tuning::Table<InventoryUsualData> g_inventory_usual{"engine_inventory"};

struct TradeShelf
{
    u32 delivery_takes; // milliseconds until the things of one are all there
    float base_within; // metres
    u32 price_asked_every; // milliseconds

    void Read(const Tuning::Section& in)
    {
        in(delivery_takes, "delivery_takes");
        in(base_within, "base_within");
        in(price_asked_every, "price_asked_every");
    }
};
inline const Tuning::Table<TradeShelf> g_trade_shelf{"engine_trade_shelf"};
