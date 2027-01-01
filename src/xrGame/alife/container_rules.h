// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCommon/xr_vector.h"
#include "xrCore/xrstring.h"
#include "xrCore/_vector2.h"
#include "xrCore/Tuning.h"

// What the configuration says of an item that holds items (docs/dead-air/CONTAINERS.md): sections alone, no object is
// needed. The items themselves are item/item_container.h.
namespace item_container
{
// configs\engine\containers.ltx
struct Containers
{
    u32 depth;

    void Read(const Tuning::Section& in)
    {
        in(depth, "depth", 1);
    }
};
inline const Tuning::Table<Containers> g_containers{"engine_containers"};

struct Rules
{
    // The place of the picture of what lies inside over the icon of the container, in the measure of 1icon_layer_x.
    struct Layer
    {
        float x{}, y{}, scale{1.f};
    };

    shared_str section;
    xr_vector<shared_str> holds, holds_not;
    u32 count{1};
    float weight{}; // kg, 0: no limit
    Ivector2 size{}; // cells of the grid, 0: no limit
    bool worn{};
    shared_str look; // empty: its own
    float antirad{};
    Layer layer;
};

// Null for a section that is no container. Read once for a section, and again when the settings have changed: nobody
// keeps the pointer.
[[nodiscard]] const Rules* rules(const shared_str& section);

// A script names a container no list has: from now on it is as one of the game's registry.
void enlist(const shared_str& section);

// The kind and the size of an item, asked of its section.
[[nodiscard]] bool fits(const Rules& container, const shared_str& item_section);

// artefact, weapon, knife, ammo, grenade, addon, outfit, helmet, backpack, food, medicine, detector, container, misc.
// Compared as a text. Whoever tells eatables apart asks here: the filters of the inventory and the containers have one
// rule.
[[nodiscard]] pcstr kind_of(const shared_str& section);

// Whether the item goes onto a weapon: some weapon names it among its scopes, silencers and launchers, or it has the picture
// of a scope itself.
[[nodiscard]] bool is_addon(const shared_str& section);

// "<item>_<container>", where the second is a container and the first fits it: the pair written as one item. False, and
// nothing changed, for any other section.
[[nodiscard]] bool split_fused(pcstr section, shared_str& item, shared_str& container);

// Whether who looks for an item by its section finds one that lies in a container: `quest_visible` of
// dead_air_x64_af_container.ltx, which a mod may say no to.
[[nodiscard]] bool looked_into();
} // namespace item_container
