// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A thing as windows show it: in the bag, on a counter, on the bench, in a hint. The game's side makes it from an
// object or from a section (xrGame/interface/sources/ItemsSource.cpp); no window asks an object.
#pragma once

#include "Include/xrRender/UIModelPicture.h"
#include "xrInterface/Model/ViewModel.h"

#include <optional>

namespace ui
{
// A picture of a sheet, in its cells (Icons.h).
struct ItemIcon
{
    shared_str texture; // none: the sheet of the items
    Ivector2 at{}, size{1, 1};

    bool operator==(const ItemIcon& other) const
    {
        return texture == other.texture && at.similar(other.at) && size.similar(other.size);
    }
};

struct ItemView
{
    static constexpr u16 NoObject = 0xFFFF;

    u16 id{NoObject};
    shared_str section, name, name_short;

    ItemIcon icon;
    // What lies over the picture: a scope, a silencer; the offset is in the picture's pixels.
    struct Layer
    {
        ItemIcon icon;
        Fvector2 offset{};
        float scale{1.f};
        bool operator==(const Layer& other) const
        {
            return icon == other.icon && offset.similar(other.offset) && fsimilar(scale, other.scale);
        }
    };
    xr_vector<Layer> layers;
    std::optional<UIModelPicture> model; // of a container, which has no icon
    Ivector2 size{1, 1};                 // in cells of the bag

    float condition{-1.f}; // 0 to 1; less than 0: it does not wear
    int uses{-1};          // left of what can be used more than once; rounds of a box
    int uses_most{};
    float weight{};
    u32 price{};

    // Two of one stack lie in one cell with a number; 0: it lies alone.
    u32 stack{};
    // EItemCategory of the filters and of the order by kind.
    u8 category{};
    bool quest{}, upgraded{}, equipped{};
    // It cannot be given to who the window is open with; the id of the string that says why, or none.
    bool refused{};
    shared_str refusal;

    // `uses` are the rounds of a box: the number over a stack is their sum.
    bool rounds{};
    // How many things lie in it; the first of them is a layer over its picture.
    u32 inside{};
    // How its section wants its cell lit whatever happens (select_mode): 1 selected, 2 marked, 3 blocked.
    u8 select_mode{};

    [[nodiscard]] u16 key() const { return id; }
    bool operator==(const ItemView& other) const;
};

// Of a thing in the game, and of one that is not there, by its section. None: there is no such thing.
struct ItemQueries
{
    Query<std::optional<ItemView>, u16> of;
    Query<std::optional<ItemView>, const shared_str&> of_section;
};
ItemQueries& items();
} // namespace ui
