// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCommon/xr_hash_map.h"
#include "xrCommon/xr_vector.h"
#include "xrCore/xr_ini.h"

#include <memory>
#include <optional>
#include <span>

// The share of its price a thing is traded for: with a friend and with an enemy, everybody else in between.
struct TradeFactors
{
    float friendly{1.0f}, hostile{1.0f};
};

// What a section of a trade config says of things, a line for each: `section = friendly, hostile` (one number is both), and
// `section =` for what is not dealt in.
class TradeList
{
public:
    using Lines = std::span<const CInifile::Item>;
    using Ref = std::shared_ptr<const TradeList>;

    // The one list of these lines: owners whose lines are the same share it.
    static Ref of(Lines lines);

    [[nodiscard]] bool refuses(const shared_str& item) const;
    [[nodiscard]] const TradeFactors* find(const shared_str& item) const;
    [[nodiscard]] bool is_of(Lines lines) const;

    explicit TradeList(Lines lines);

private:
    xr_vector<CInifile::Item> m_lines;
    xr_flat_hash_map<shared_str, std::optional<TradeFactors>> m_items;
};

// The lists of one who trades: what he buys, sells and lets others see of his things. One that is missing refuses nothing.
struct TradeLists
{
    TradeList::Ref buys, sells, shows;
};

// How one trades: the shares of his section, or of a script, for what no list names.
struct TradeTerms : TradeLists
{
    TradeFactors buys_for, sells_for;
    float least_condition{}; // of what he buys
    std::optional<float> buys_exponent, sells_exponent;

    TradeTerms() = default;
    explicit TradeTerms(const shared_str& section);

    // Null for what he does not deal in, by his own list or everybody's.
    [[nodiscard]] const TradeFactors* find(bool buying, const shared_str& item) const;
    [[nodiscard]] bool shows_item(const shared_str& item) const;
    // The power the condition of a thing is raised to in its price.
    [[nodiscard]] float exponent(bool buying, float usual) const;
};

// The lists that hold for everybody, after his own. They are a level's: its end forgets them.
TradeLists& everybodys_trade();
void forget_everybodys_trade();

// What is left of a price: by the condition, and by what the one who names it thinks of the other.
float condition_share(float condition, float exponent);
float attitude_share(const TradeFactors& factors, int attitude);
// The price of a thing in roubles, 1 at least. `extra` and `discount` are of the scripts.
u32 trade_price(float cost, float worn, float share, float extra, std::optional<float> discount);
