// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "SoundNames.h"

#include "xrSound/SoundTypes.h"

#include <charconv>

namespace SoundNames
{
xr_string normal(pcstr name)
{
    xr_string out = name ? name : "";
    for (char& c : out)
        c = c == '/' ? '\\' : char(tolower(u8(c)));
    const size_t first = out.find_first_not_of(" \t\\");
    const size_t last = out.find_last_not_of(" \t");
    out = first == xr_string::npos ? xr_string() : out.substr(first, last - first + 1);
    if (out.size() > 4 && out.ends_with(".ogg"))
        out.resize(out.size() - 4);
    return out;
}

bool matches(pcstr mask, pcstr name)
{
    pcstr star = nullptr;
    pcstr resume = nullptr;
    while (*name)
    {
        if (*mask == '*')
        {
            star = mask++;
            resume = name;
        }
        else if (*mask == *name)
        {
            ++mask;
            ++name;
        }
        else if (star)
        {
            mask = star + 1;
            name = ++resume;
        }
        else
            return false;
    }
    while (*mask == '*')
        ++mask;
    return !*mask;
}

std::optional<u32> number_of(std::string_view rest)
{
    u32 number;
    const auto [end, error] = std::from_chars(rest.data(), rest.data() + rest.size(), number);
    const size_t digits = size_t(end - rest.data());
    if (error != std::errc() || rest.substr(digits) != ".ogg" || (rest.front() == '0' && digits > 1))
        return {};
    return number;
}

bool type_of(const xr_string& word, u32& type)
{
    static constexpr std::pair<pcstr, u32> types[] = {
        {"no_sound", SOUND_TYPE_NO_SOUND}, {"weapon", SOUND_TYPE_WEAPON}, {"item", SOUND_TYPE_ITEM},
        {"monster", SOUND_TYPE_MONSTER}, {"anomaly", SOUND_TYPE_ANOMALY}, {"world", SOUND_TYPE_WORLD},
        {"picking_up", SOUND_TYPE_PICKING_UP}, {"dropping", SOUND_TYPE_DROPPING}, {"hiding", SOUND_TYPE_HIDING},
        {"taking", SOUND_TYPE_TAKING}, {"using", SOUND_TYPE_USING}, {"shooting", SOUND_TYPE_SHOOTING},
        {"empty_clicking", SOUND_TYPE_EMPTY_CLICKING}, {"bullet_hit", SOUND_TYPE_BULLET_HIT},
        {"recharging", SOUND_TYPE_RECHARGING}, {"dying", SOUND_TYPE_DYING}, {"injuring", SOUND_TYPE_INJURING},
        {"step", SOUND_TYPE_STEP}, {"talking", SOUND_TYPE_TALKING}, {"attacking", SOUND_TYPE_ATTACKING},
        {"eating", SOUND_TYPE_EATING}, {"idle", SOUND_TYPE_IDLE}, {"object_breaking", SOUND_TYPE_OBJECT_BREAKING},
        {"object_colliding", SOUND_TYPE_OBJECT_COLLIDING}, {"object_exploding", SOUND_TYPE_OBJECT_EXPLODING},
        {"ambient", SOUND_TYPE_AMBIENT}, {"item_picking_up", SOUND_TYPE_ITEM_PICKING_UP},
        {"item_dropping", SOUND_TYPE_ITEM_DROPPING}, {"item_hiding", SOUND_TYPE_ITEM_HIDING},
        {"item_taking", SOUND_TYPE_ITEM_TAKING}, {"item_using", SOUND_TYPE_ITEM_USING},
        {"weapon_shooting", SOUND_TYPE_WEAPON_SHOOTING}, {"weapon_empty_clicking", SOUND_TYPE_WEAPON_EMPTY_CLICKING},
        {"weapon_bullet_hit", SOUND_TYPE_WEAPON_BULLET_HIT}, {"weapon_recharging", SOUND_TYPE_WEAPON_RECHARGING},
        {"monster_dying", SOUND_TYPE_MONSTER_DYING}, {"monster_injuring", SOUND_TYPE_MONSTER_INJURING},
        {"monster_step", SOUND_TYPE_MONSTER_STEP}, {"monster_talking", SOUND_TYPE_MONSTER_TALKING},
        {"monster_attacking", SOUND_TYPE_MONSTER_ATTACKING}, {"monster_eating", SOUND_TYPE_MONSTER_EATING},
        {"anomaly_idle", SOUND_TYPE_ANOMALY_IDLE}, {"world_object_breaking", SOUND_TYPE_WORLD_OBJECT_BREAKING},
        {"world_object_colliding", SOUND_TYPE_WORLD_OBJECT_COLLIDING},
        {"world_object_exploding", SOUND_TYPE_WORLD_OBJECT_EXPLODING}, {"world_ambient", SOUND_TYPE_WORLD_AMBIENT},
    };
    const auto it = std::ranges::find_if(types, [&word](const auto& t) { return word == t.first; });
    if (it == std::end(types))
        return false;
    type = it->second;
    return true;
}
} // namespace SoundNames
