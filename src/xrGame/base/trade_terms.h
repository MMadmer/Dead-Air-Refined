// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCommon/xr_hash_map.h"
#include "xrCommon/xr_string.h"
#include "xrCommon/xr_vector.h"
#include "xrCore/xr_ini.h"

#include <array>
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

// The kinds of goods the life of the world counts in a base (docs/dead-air/LIFE.md, 13), and what a
// scarce one costs. Which thing is of which kind its class and its own keys say, a row of the settings for each kind:
//   classes = A, B, C_*       of the things of this kind; a star ends a prefix, and a whole name goes before one
//   any = key > number, ...   one of them has to hold of the thing's section, where a key it does not have is 0
//   none = key > number, ...  not one of them may
//   price_most, price_least   thousandths of the price where the index of supply is at its least and at its greatest
//   kept_sold                 how many of the things sold to one trader a delivery leaves him
class TradeGoods
{
public:
    static constexpr u32 kinds = 6;
    static constexpr u8 no_kind = 0xff;
    static constexpr s32 usual = 1000; // the index at which a shelf is what the trade files say
    using Supply = std::array<s32, kinds>; // the index of each kind
    static constexpr Supply usual_supply{usual, usual, usual, usual, usual, usual};

    // Sections of the settings in the order of the kinds, and the least and the greatest index the life counts to.
    TradeGoods(std::span<const shared_str> rows, s32 scarcest, s32 fullest);

    [[nodiscard]] u8 kind_of(const shared_str& section) const;
    [[nodiscard]] u32 kept_sold(u8 kind) const { return kind < m_rows.size() ? m_rows[kind].kept_sold : 0; }
    [[nodiscard]] u32 price(u32 of_the_files, u8 kind, s32 index) const;

private:
    struct Condition
    {
        xr_string key;
        float bound{};
        bool less{};
    };
    struct Row
    {
        xr_vector<xr_string> classes;
        xr_vector<Condition> any, none;
        s32 price_most{}, price_least{};
        u32 kept_sold{};
    };

    static xr_vector<Condition> conditions(const shared_str& row, pcstr line);
    static bool fits(const Row& row, const shared_str& section, const xr_string& of_class, bool whole_name);

    s32 m_scarcest, m_fullest;
    xr_vector<Row> m_rows;
    mutable xr_flat_hash_map<shared_str, u8> m_kinds;
};

// Null until a life has said what it counts: then nothing has a kind.
const TradeGoods* trade_goods();
void set_trade_goods(std::unique_ptr<const TradeGoods> goods);

// What went over a counter since it was asked last: `worth` in roubles, more than 0 when the trader got it.
struct TradeDeal
{
    u16 trader;
    u8 kind;
    s64 worth;
};
void note_deal(u16 trader, u8 kind, s64 worth);
xr_vector<TradeDeal> take_deals();
