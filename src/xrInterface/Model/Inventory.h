// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The window of things (CUIActorMenu) in its four modes. The game's side (xrGame/interface/sources/InventorySource.cpp)
// holds the session: whose things these are, what lies on the tables of a trade, what may go where. The window shows lists
// and asks for moves; a thing is its number.
#pragma once

#include "xrInterface/Model/Items.h"
#include "xrInterface/Model/Person.h"

// The numbers are known to scripts.
enum EDDListType
{
    iInvalid,
    iActorSlot,
    iActorBag,
    iActorBelt,

    iActorTrade,
    iPartnerTradeBag,
    iPartnerTrade,
    iDeadBodyBag,
    iQuickSlot,
    iTrashSlot,
    iListTypeMax
};

enum EMenuMode
{
    mmUndefined,
    mmInventory,
    mmTrade,
    mmUpgrade,
    mmDeadBodySearch,
};

namespace ui
{
// The places on the player, by the numbers of the game (base/inventory_space.h); any other is a mod's own.
namespace places
{
constexpr u16 Own = 0; // the one the thing is made for
constexpr u16 Knife = 1, First = 2, Second = 3, Grenade = 4, Sidearm = 5, Outfit = 7, Detector = 9, Helmet = 12;
constexpr u16 Binocular = 14, Backpack = 15;
} // namespace places

struct SlotView
{
    u16 slot{};
    ItemView item;   // of no number: the slot is empty
    xr_vector<ItemView> with; // what follows it of its kind, in the same cell
    bool blocked{};  // by what is worn: a helmet by an outfit
    bool active{};   // in the hands

    [[nodiscard]] u16 key() const { return slot; }
    bool operator==(const SlotView&) const = default;
};

// A slot that the window shows because a module asks for it (docs/dead-air/MODDING.md); the nodes of the layout have its name.
struct ExtraPlace
{
    u16 slot{};
    shared_str name;
};

struct QuickSlotView
{
    u8 index{};
    shared_str section; // none: it is empty
    ItemView item;
    u32 count{};        // in the bag; none left: the picture is dim

    [[nodiscard]] u8 key() const { return index; }
    bool operator==(const QuickSlotView&) const = default;
};

struct LoadView
{
    float weight{}, most{}; // what the bag shows: the weight and what may be carried
    // Up to `walk` it costs him nothing; `over` is the end of the scale: past it he slows down.
    float walk{}, over{};
    float volume{}, volume_most{}; // of a box that has one
    shared_str hint; // ready to show

    bool operator==(const LoadView&) const = default;
};

// One side of the trade: what lies on its table.
struct DealView
{
    u32 sum{};
    float weight{};
    bool affordable{true}; // by who pays
    bool operator==(const DealView&) const = default;
};

// A row of the menu of a thing.
struct ItemAct
{
    int act{};       // EUIMessages, INVENTORY_...
    shared_str words; // ready to show
    int with{};      // which of several: a script's row, the slot of the weapon an addon goes to, a container's number
    bool all{};      // the whole stack
};

// What goes with a thing: rounds with their weapon, an addon with what it fits.
struct RelatedView
{
    xr_vector<u16> items;
    xr_vector<u16> slots; // it could be put into
    bool belt{}, quick{};
};

// What was done with a thing just now, for the ear.
enum class Deed : u8
{
    ToSlot,
    ToBelt,
    ToBag,
    Dropped,
    Attached,
    Detached,
    Used
};

struct DoneView
{
    u32 number{}; // grows
    Deed deed{};

    [[nodiscard]] u32 key() const { return number; }
    bool operator==(const DoneView&) const = default;
};

// A refusal with nothing to say is an empty string.
struct Inventory final : Model
{
    Field<EMenuMode> mode{*this, mmUndefined};
    // Rises when the window opens or another one is searched: the lists are laid out anew.
    Field<u32> session{*this};

    Field<PersonView> actor{*this}, partner{*this};
    Field<shared_str> box{*this}; // the name of what is searched when nobody is
    Field<u32> money{*this};
    Field<std::optional<u32>> partner_money{*this}; // none: he does not say
    Field<shared_str> clock{*this};

    List<ItemView> bag{*this}, belt{*this};
    List<SlotView> slots{*this};
    xr_vector<ExtraPlace> extra_places; // stays as it is while the game goes on
    Field<u32> belt_size{*this};
    List<QuickSlotView> quick{*this};
    // The things of the other side: a trader's stock, a body, a box; the tables of the trade.
    List<ItemView> theirs{*this}, sells{*this}, buys{*this};

    Field<LoadView> load{*this}, their_load{*this};
    Field<DealView> sell{*this}, buy{*this};

    // Each asks the game and answers with the id of a string when it refuses. A thing moved into a slot takes the place of
    // what is there.
    Command<u16 /*item*/, EDDListType /*to*/, u16 /*slot*/> move;
    Command<u16 /*item*/, u16 /*onto*/> put_onto; // an addon onto a weapon
    Command<u16 /*item*/> use;
    Command<xr_vector<u16> /*items*/> drop, donate;
    Command<xr_vector<u16> /*a stack, what was chosen first*/, ItemAct> act;
    Command<u8 /*quick slot*/, shared_str /*section; none: empty*/> set_quick;
    Command<xr_vector<u16> /*shown; none: all*/> take_all, store_all;
    Command<int /*-1: sell, 1: buy, 0: both*/> trade;
    Command<EMenuMode> closed;

    Query<bool, u16 /*item*/, EDDListType, u16 /*slot*/> may;
    // Where a double click sends it; iInvalid: it is used, or stays.
    Query<EDDListType, u16 /*item*/, EDDListType /*from*/> way;
    Query<xr_vector<ItemAct>, const xr_vector<u16>& /*a stack, what was chosen first*/> acts;
    Query<RelatedView, u16 /*item*/> related;
    // By the trader, for the hint; none with the refusal in the thing itself.
    Query<std::optional<u32>, u16 /*item*/> price;

    // The number of what is searched when nobody is; PersonView::Nobody: nothing is.
    Field<u16> box_id{*this, PersonView::Nobody};
    Field<u32> belt_most{*this};
    Field<bool> barter{*this}; // he takes things for things
    Field<bool> storing{*this}; // things may be put into what is searched
    Field<bool> over{*this}; // who the window is open with is gone or too far
    List<DoneView> deeds{*this}; // the last ones
    Field<ItemView> box_look{*this}; // the picture of what is searched when nobody is; it is no thing and has no number

    // Whom the window is about, by number; PersonView::Nobody: none.
    Command<u16> with_actor, with_partner, with_box;
    Command<bool> anywhere; // the distance to the other side does not matter until the window closes
    // The game begins a mode; then, with the lists shown, the scripts hear of it.
    Command<EMenuMode> opened, told;
    // A double click: to where it belongs, or it is used.
    Command<u16 /*item*/, EDDListType /*from*/> send;
    Command<u16 /*item*/, u16 /*slot*/, bool /*in place of what is there*/> wear;
    // The scripts hear of the thing under the cursor.
    Command<u16 /*item*/> looked_at, looked_away;

    Query<std::optional<u16>, u16 /*item*/> worn_like; // what hangs where the thing would
    // A box of rounds is sold with all of its stack, anything else alone.
    Query<std::optional<u32>, const xr_vector<u16>& /*a stack, what was chosen first*/> stack_price;
    // A thing was dropped on another; true: a script took it on itself and nothing more is done.
    Query<bool, u16 /*item*/, u16 /*onto*/, EDDListType /*from*/, EDDListType /*to*/> taken_over;
    // The same of a container that has it now.
    Query<bool, u16 /*item*/, u16 /*onto*/> put_into;
};

Inventory& inventory();
} // namespace ui
