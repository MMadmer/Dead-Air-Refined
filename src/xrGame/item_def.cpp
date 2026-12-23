// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "item_def.h"
#include "xrEngine/StringTable/StringTable.h"

namespace
{
constexpr pcstr item_keys[] = {"immunities_sect", "inv_name", "inv_name_short", "inv_weight", "cost"};
constexpr pcstr icon_keys[] = {"inv_grid_x", "inv_grid_y", "inv_grid_width", "inv_grid_height"};

template <size_t N>
bool has_all(const CInifile& ini, pcstr section, const pcstr (&keys)[N])
{
    return std::ranges::all_of(keys, [&](pcstr key) { return ini.line_exist(section, key); });
}

template <size_t N>
void read_all(const CInifile& ini, const shared_str& section, const pcstr (&keys)[N])
{
    for (const pcstr key : keys)
        ini.r_string(section, key);
}

shared_str translated(const shared_str& id) { return id.size() ? StringTable().translate(id) : shared_str(""); }
} // namespace

Frect ItemIcon::texture_rect() const
{
    const Fvector2 lt{x * cell, y * cell};
    return Frect().set(lt.x, lt.y, width * cell + lt.x, height * cell + lt.y);
}

const ItemDef ItemDef::unknown{};

ItemDef::ItemDef(const CInifile& ini, const shared_str& section_) : section(section_)
{
    // The reader knows sections by their lower-case names.
    string256 from{};
    if (section.size())
    {
        xr_strcpy(from, section.c_str());
        xr_strlwr(from);
    }

    const auto read = [&](auto& value, pcstr key) { ini.read_if_exists(value, from, key); };
    const auto read_string = [&](shared_str& value, pcstr key) { value = ini.read_if_exists<pcstr>(from, key, nullptr); };

    m_is_item = has_all(ini, from, item_keys);
    m_has_icon = has_all(ini, from, icon_keys);

    read_string(m_name, "inv_name");
    read_string(m_name_short, "inv_name_short");
    read_string(m_description, "description");

    read(weight, "inv_weight");
    read(cost, "cost");
    if (const pcstr immunities_section = ini.read_if_exists<pcstr>(from, "immunities_sect", nullptr))
        immunities.LoadImmunities(immunities_section, &ini);

    // The configuration counts slots from -1, the engine from 0.
    base_slot = u16(ini.read_if_exists<u32>(from, "slot", NO_ACTIVE_SLOT - 1) + 1);

    read(belt, "belt");
    read(can_take, "can_take");
    read(can_trade, "can_trade");
    read(quest_item, "quest_item");
    read(system_item, "system_item");
    read(no_stack, "dont_stack");
    read(ignores_slots_blocked, "ignore_slots_blocked");
    read(uses_condition, "use_condition");
    read(highlight_equipped, "highlight_equipped");
    if (base_slot != NO_ACTIVE_SLOT || belt)
    {
        read(default_to_ruck, "default_to_ruck");
        read(sprint_allowed, "sprint_allowed");
        read(control_inertion, "control_inertion_factor");
    }
    read(condition_drain, "condition_drain");
    read(holder_range, "holder_range_modifier");
    read(holder_fov, "holder_fov_modifier");

    quick_kind = from;
    if (const pcstr tail = strrchr(from, '_');
        tail && tail[1] && std::all_of(tail + 1, tail + xr_strlen(tail), [](char c) { return isdigit(u8(c)); }))
    {
        const xr_string base(from, size_t(tail - from));
        if (ini.section_exist(base.c_str()))
        {
            quick_kind = base.c_str();
            quick_uses = u32(atoi(tail + 1));
        }
    }

    read_string(icon.texture, "icons_texture");
    read(icon.x, "inv_grid_x");
    read(icon.y, "inv_grid_y");
    read(icon.width, "inv_grid_width");
    read(icon.height, "inv_grid_height");

    addon_icon = icon;
    read(addon_icon.x, "inv_grid_addon_x");
    read(addon_icon.y, "inv_grid_addon_y");
    read(addon_icon.width, "inv_grid_addon_width");
    read(addon_icon.height, "inv_grid_addon_height");

    const auto rect = [&](auto x, pcstr x_key, pcstr y_key, pcstr width_key, pcstr height_key) {
        auto y = x, width = x, height = x;
        read(x, x_key);
        read(y, y_key);
        read(width, width_key);
        read(height, height_key);
        return _rect<decltype(x)>().set(x, y, width, height);
    };
    kill_message = rect(0.f, "kill_msg_x", "kill_msg_y", "kill_msg_width", "kill_msg_height");
    upgrade_icon = rect(0, "upgr_icon_x", "upgr_icon_y", "upgr_icon_width", "upgr_icon_height");
}

void ItemDef::require_item(const CInifile& ini) const
{
    if (!m_is_item)
        read_all(ini, section, item_keys);
    R_ASSERT3(weight >= 0.f, "An item weighs less than nothing", section.c_str());
}

void ItemDef::require_icon(const CInifile& ini) const
{
    if (!m_has_icon)
        read_all(ini, section, icon_keys);
}

const ItemDef::Texts& ItemDef::texts() const
{
    if (const u32 revision = CStringTable::Revision(); m_texts.revision != revision)
        m_texts = {revision, translated(m_name), translated(m_name_short), translated(m_description)};
    return m_texts;
}

const ItemDef& ItemDefTable::operator[](const shared_str& section)
{
    return m_defs.try_emplace(section, *pSettings, section).first->second;
}

void ItemDefTable::reread()
{
    for (auto& [section, def] : m_defs)
    {
        if (pSettings->section_exist(section))
            def = ItemDef(*pSettings, section);
    }
}

ItemDefTable& item_defs()
{
    static ItemDefTable table;
    return table;
}

const ItemIcon& item_icon(const shared_str& section)
{
    const ItemDef& def = item_defs()[section];
    def.require_icon(*pSettings);
    return def.icon;
}
