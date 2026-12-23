// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the configuration says of an item's section, read once: every item of the section, its icon and whoever counts
// items share one definition. An item keeps of its own only what may come to differ from its section: the condition,
// the weight and the cost with upgrades.
#pragma once

#include "xrCommon/xr_hash_map.h"
#include "hit_immunity.h"
#include "xrServerEntities/inventory_space.h"

class CInifile;

// A place in an atlas of inventory icons, in cells.
struct ItemIcon
{
    static constexpr float cell{50.f}; // pixels

    shared_str texture; // empty: the game's own atlas
    float x{}, y{}, width{}, height{};

    Frect texture_rect() const;
};

class ItemDef
{
public:
    // An item before its section is known.
    static const ItemDef unknown;

    ItemDef() = default;
    ItemDef(const CInifile& ini, const shared_str& section);

    // A section without a key an item cannot do without stops the game, in the words of the configuration's reader.
    void require_item(const CInifile& ini) const;
    void require_icon(const CInifile& ini) const;
    bool has_icon() const { return m_has_icon; }

    // In the language of the moment.
    const shared_str& name() const { return texts().name; }
    const shared_str& name_short() const { return texts().name_short; }
    const shared_str& description() const { return texts().description; }

public:
    shared_str section;

    float weight{};
    u32 cost{};
    u16 base_slot{NO_ACTIVE_SLOT};

    bool belt{};
    bool can_take{true};
    bool can_trade{true};
    bool quest_item{};
    bool system_item{};
    bool no_stack{};
    // The item may be activated (and stays up) while inventory slots are blocked by a no-weapon zone, a ladder or a
    // vehicle: it is not a weapon.
    bool ignores_slots_blocked{};
    bool uses_condition{};
    bool highlight_equipped{};
    bool default_to_ruck{true};
    bool sprint_allowed{true};

    float control_inertion{1.f};
    float condition_drain{}; // per second of work
    float holder_range{1.f};
    float holder_fov{1.f};
    CHitImmunity immunities;

    // A multi-use item is one section per uses left, each inheriting the last (vodka, vodka_2, vodka_3). Its kind is
    // the section without the uses; a section with no such base is a kind of its own, with one use.
    shared_str quick_kind;
    u32 quick_uses{1};

    ItemIcon icon;
    // The icon as an attachment over a weapon's one.
    ItemIcon addon_icon;
    Frect kill_message{};
    Irect upgrade_icon{};

private:
    struct Texts
    {
        u32 revision{u32(-1)};
        shared_str name, name_short, description;
    };
    const Texts& texts() const;

    shared_str m_name, m_name_short, m_description;
    mutable Texts m_texts;
    bool m_is_item{};
    bool m_has_icon{};
};

// Of the main thread, like the items themselves. A definition stays where it is for as long as the game runs.
class ItemDefTable
{
public:
    // The section of an item, or any other: what it does not say is left at its default.
    const ItemDef& operator[](const shared_str& section);
    // The settings were read again.
    void reread();

private:
    xr_node_hash_map<shared_str, ItemDef> m_defs;
};

ItemDefTable& item_defs();

// The icon of a section that has to have one.
const ItemIcon& item_icon(const shared_str& section);
