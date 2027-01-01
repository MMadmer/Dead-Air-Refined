// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a card of a thing tells of it, and things set side by side. The game's side
// (xrGame/interface/sources/ItemDetailsSource.cpp) names the rows and measures them; a row stands in a layout under its
// name, so a layout chooses which of them it shows and how.
#pragma once

#include "xrInterface/Model/Items.h"
#include "xrInterface/Model/Workshop.h"

#include <optional>
#include <span>

namespace ui
{
enum class Tone : u8
{
    Plain,
    Good,
    Warn,
    Bad
};

// A value seen as a scale: the condition, the accuracy, what a suit guards from.
struct ItemScale
{
    shared_str row; // condition, damage, burn_immunity: a node of the layout
    shared_str name; // ready to show: the hint of its sign
    float share{}; // 0 to 1
    float was{-1.f}; // of the thing it is measured against; less than 0: against nothing
    Tone tone{Tone::Plain}; // of what is lit of it in both

    bool operator==(const ItemScale& other) const
    {
        return row == other.row && name == other.name && fsimilar(share, other.share) && fsimilar(was, other.was) && tone == other.tone;
    }
};

// A value told as a number: what a medicine, a meal or an artefact does. The number is the one of the settings: the node of
// its row says how many times larger it is shown and in what units.
struct ItemFact
{
    shared_str row; // boost_health_restore, radiation_immunity, additional_weight, filters: a node of the layout
    shared_str name;
    float value{};
    Tone tone{Tone::Plain}; // whether it does good
    int left{}, whole{}; // seconds it goes on for yet, of how many; 0: it is not one that works now, or it is over

    bool operator==(const ItemFact&) const = default;
};

// What a weapon fires and what is in it.
struct ItemRounds
{
    struct Kind
    {
        ItemView item;
        bool loaded{};
    };
    xr_vector<Kind> kinds;
    int left{}, most{};
};

// A list of the description under a sign in place of its heading.
struct ItemNote
{
    shared_str sign; // a kind of the shapes; none: only words
    xr_string words;
};

struct ItemCard
{
    enum class Kind : u8
    {
        Plain,
        Weapon,
        Armour, // a suit, a helmet
        Worth // an artefact, a backpack: it is worth what its numbers are
    };

    ItemView item;
    Kind kind{Kind::Plain};
    float weight{}; // of everything that lies in its cell
    xr_vector<ItemScale> scales;
    xr_vector<ItemFact> facts;
    std::optional<ItemRounds> rounds;
    xr_string faults; // of a weapon, a line
    xr_vector<EffectView> upgrades; // what the installed ones give together
    xr_string story;
    xr_vector<ItemNote> notes;
    xr_string text; // the description as it is written, for a layout that has no place for its parts
};

struct ItemAsk
{
    u16 id{ItemView::NoObject};
    u16 compare{ItemView::NoObject}; // the thing it is measured against
    bool pristine{}; // the same thing as if nothing of it were worn, measured against what it is now
    std::span<const u16> pile; // what lies with it in one cell
};

struct ItemDetails
{
    // None: there is no such thing.
    Query<std::optional<ItemCard>, const ItemAsk&> card;
    Query<std::optional<ItemCard>, const shared_str& /*section*/> card_of_section;
    // Another number when a card of the thing would tell something else; 0: the thing is gone.
    Query<u32, u16 /*item*/> state;
};
ItemDetails& item_details();

enum class ComparePurpose : u8
{
    Use, // the one to keep
    Sale // the one to sell
};

struct ComparedItem
{
    ItemView item;
    float score{-1.f}; // 0 to 1; less than 0: things of this kind have none
    bool best{};

    [[nodiscard]] u16 key() const { return item.id; }
    bool operator==(const ComparedItem& other) const { return item == other.item && fsimilar(score, other.score) && best == other.best; }
};

// A property that counts for the purpose and is not the same for all.
struct ComparedRow
{
    struct Cell
    {
        float share{-1.f}; // how close it is to the best of the row; less than 0: the thing has no such property
        shared_str words;
        bool best{};

        bool operator==(const Cell& other) const { return fsimilar(share, other.share) && words == other.words && best == other.best; }
    };

    shared_str id, name;
    xr_vector<Cell> cells; // as `items`
    bool counts{true}; // for the purpose, and tells the things apart

    [[nodiscard]] const shared_str& key() const { return id; }
    bool operator==(const ComparedRow&) const = default;
};

struct Comparison final : Model
{
    Field<ComparePurpose> purpose{*this, ComparePurpose::Use};
    // Things that left the game leave it as well; with fewer than two there is nothing to compare.
    List<ComparedItem> items{*this};
    List<ComparedRow> rows{*this}; // the weightiest first, those that do not count after them

    Command<std::span<const u16>> open;
    Command<ComparePurpose> choose;
};
Comparison& comparison();

// The number as the language of the game writes it: 5,13 or 5.13. No more digits after the mark than are needed.
[[nodiscard]] xr_string decimal(float value, int decimals, bool sign = false);
// Seconds in the largest unit they fill: 45 s, 4 min, 2 h, by the words of the language.
[[nodiscard]] xr_string time_left(int seconds);
} // namespace ui
