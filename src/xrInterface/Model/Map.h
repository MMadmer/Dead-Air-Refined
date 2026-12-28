// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The maps of the player: the sheets they are drawn from and the marks on them. The game's side fills it
// (xrGame/interface/sources/MapSource.cpp); the map of the PDA, the map of a module's page and the small map show it.
#pragma once

#include "xrInterface/Model/ViewModel.h"

#include <optional>

class CUIPropertiesBox;
class CUIXml;

namespace ui
{
// Names a mark. Once the mark is gone its number finds nothing. 0: none.
using MarkId = u32;

// What a node of map_spots.xml makes a window of.
enum class MarkWindow : u8
{
    Plain,
    MiniMap, // tells the storeys apart
    Complex, // with icons around it and a timer
};

struct MarkNode
{
    shared_str path;
    MarkWindow window{};
};

// The windows of one mark on one map, by the numbers of their nodes.
struct MarkLook
{
    static constexpr u16 Nothing{u16(-1)};

    u16 spot{Nothing};
    u16 pointer{Nothing}; // at the edge of the map, to a mark past it
    u16 border{Nothing};

    bool operator==(const MarkLook&) const = default;
};

struct MarkView
{
    MarkId id{};
    // Grows with every mark added, and those of the tasks come after all others: they are drawn over them.
    u32 order{};
    u16 object{}; // the number of the object of the game it stands over
    shared_str level;
    Fvector2 at{};       // on the ground of its level, in metres
    float heading{};     // where its object looks
    s8 storey{};         // above the player, below him, or on his own
    MarkLook on_level;
    MarkLook on_mini;
    bool followed{};     // of the task the player follows
    bool faint{};        // of another step of that task
    bool of_task{};      // of a task in progress
    std::optional<u32> color; // a script gave it one
    u32 appeared{};      // of dwTimeContinual
    shared_str timer;    // the time left, empty: it has none
    // Of a mark on another level: where to leave the player's level for it.
    std::optional<Fvector2> way_out;

    [[nodiscard]] MarkId key() const { return id; }
    bool operator==(const MarkView& other) const;
};

// What is told of a mark or of a task under the cursor: words alone, or the card of a task.
struct MapCard
{
    shared_str words;
    shared_str picture, name, text;
    shared_str received;
    shared_str left; // the time; empty: the task has no end

    [[nodiscard]] bool OfTask() const { return name.size() != 0; }
};

// The sheet of a level, or of the whole Zone.
struct MapSheet
{
    static constexpr pcstr Zone = "global_map";

    shared_str name, texture;
    Frect ground{};      // what it shows: metres of a level, units of the Zone
    Frect on_zone{};     // the place of a level on the map of the Zone
    float zoom_most{1.f}; // of the map of the Zone
};

// Where the player stands.
struct MapPlace
{
    shared_str level;
    Fvector2 at{};

    bool operator==(const MapPlace& other) const { return level == other.level && at.similar(other.at); }
};

class Map final : public Model
{
public:
    // In the order they are drawn.
    List<MarkView> marks{*this};
    Field<MapPlace> player{*this};
    // Another number after every reading of map_spots.xml: a window made before it is of the past.
    Field<u32> looks{*this};

    // map_spots.xml for this screen and its nodes by the numbers of MarkLook.
    Query<CUIXml*> spots;
    Query<MarkNode, u16> node;
    // The levels which have a map of their own, and the sheets by their names.
    Query<xr_vector<shared_str>> levels;
    Query<std::optional<MapSheet>, const shared_str&> sheet;
    Query<std::optional<MapCard>, MarkId> card;

    // The task of the mark becomes the one the player follows.
    Command<MarkId> follow;
    // The menu of a mark is filled by the scripts of the game and heard by them.
    Command<MarkId, CUIPropertiesBox&> fill_menu;
    Command<MarkId, CUIPropertiesBox&> menu_chosen;
    // The words of a mark the player set himself; none: it is not his own.
    Query<std::optional<shared_str>, MarkId> own_words;
    Command<MarkId, const shared_str&> rename;
    Command<MarkId> remove;
    // The map is opened.
    Command<> shown;
};

Map& map();
} // namespace ui
