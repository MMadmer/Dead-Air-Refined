// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The bench of a technician: the thing on it, the tree of its upgrades with what each does and costs, the repair and
// the questions of both. The game's side is xrGame/interface/sources/WorkshopSource.cpp.
#pragma once

#include "xrInterface/Model/Items.h"
#include "xrInterface/Model/Person.h"

#include <optional>

namespace ui
{
// How an upgrade stands to the thing on the bench. Its picture shows it; words are left to what a picture cannot say.
enum class UpgradeState : u8
{
    Free, // can be installed now
    Installed,
    Closed, // one before it is missing
    Taken, // another one of its group is installed
    Tools, // the technician lacks a set of tools
    Money, // the player lacks the price
    Refused,
    Unknown, // nobody tells its price and effects
};

// What an upgrade does to one property of a thing.
struct EffectView
{
    shared_str property; // of upgrades_properties.ltx
    shared_str icon; // a texture
    u32 color{0xFFFFFFFF}; // of the icon
    shared_str words; // as the game or a mod says it, with the name of the property
    shared_str value; // the same without the name, sign and per cent; none: the name says all
    int percent{}; // 0: it is not measured so
    s8 way{}; // 1: more, -1: less, 0: neither
    s8 good{}; // 1: a gain, -1: a loss, 0: the property is not known here

    [[nodiscard]] const shared_str& key() const { return property; }
    bool operator==(const EffectView&) const = default;
};

struct UpgradeView
{
    shared_str id;
    shared_str name, description; // ready to show
    shared_str picture; // a texture
    int column{}, row{}; // of the scheme
    shared_str group; // a thing takes one upgrade of a group
    xr_vector<shared_str> after; // one of these comes first; none: nothing does
    UpgradeState state{UpgradeState::Free};
    shared_str kit; // Tools: the section of the set that is missing, when the scripts name it
    shared_str refusal; // why it cannot be installed, ready to show; none: the picture says it
    std::optional<u32> price;
    bool affordable{true};
    xr_vector<EffectView> effects;

    [[nodiscard]] const shared_str& key() const { return id; }
    bool operator==(const UpgradeView&) const = default;
};

struct BenchView
{
    ItemView item; // of no number: the bench is empty
    // The large picture of the thing, a piece of a sheet in pixels; no texture: it has none of its own.
    shared_str sheet;
    Ivector2 at{}, size{};
    // How large the thing is on the panel the points of its scheme were marked on.
    Fvector2 span{};
    shared_str scheme; // a template of inventory_upgrade.xml; none: the thing has no upgrades
    int condition{-1}; // per cent; less than 0: it does not wear
    bool faults{}; // it has some a repair puts right
    bool repair{}; // there is something to repair

    bool operator==(const BenchView& other) const
    {
        return item == other.item && sheet == other.sheet && at.similar(other.at) && size.similar(other.size) &&
            span.similar(other.span) && scheme == other.scheme && condition == other.condition &&
            faults == other.faults && repair == other.repair;
    }
};

// What the technician asks before he starts, or says when he does not.
struct BenchQuestion
{
    shared_str words; // ready to show
    shared_str note; // what else comes of it, ready to show
    shared_str upgrade; // its id; none: of the repair
    bool refusal{}; // there is nothing to agree to

    bool operator==(const BenchQuestion&) const = default;
};

struct Workshop final : Model
{
    Field<PersonView> technician{*this};
    Field<BenchView> bench{*this};
    List<UpgradeView> upgrades{*this};
    Field<std::optional<BenchQuestion>> question{*this};

    Command<u16 /*technician*/> open;
    Command<> close;
    Command<u16 /*item; ItemView::NoObject: nothing*/> lay;
    // Both only ask: `question` holds what is said, `answer` does it or not.
    Command<const shared_str& /*upgrade*/> install;
    Command<> repair;
    Command<bool> answer;

    // Whether the thing has upgrades or can be repaired: it is shown among the things for the technician.
    Query<bool, u16 /*item*/> fits;
};

Workshop& workshop();

// A sum as windows show it: its thousands apart, with the currency.
[[nodiscard]] shared_str sum_words(u32 sum);
// The same of a sum that changes hands: "+4 500 RU".
[[nodiscard]] shared_str change_words(int sum);
} // namespace ui
