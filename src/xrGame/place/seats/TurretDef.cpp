// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "object/seats/TurretDef.h"
#include "place/mounted_guns.h"

#include "Include/xrRender/Kinematics.h"

std::optional<TurretDef> TurretDef::read(const CInifile& config, const pcstr section, IKinematics& model)
{
    bool whole = true;
    const auto word = [&](const pcstr key) { return config.line_exist(section, key) ? config.r_string(section, key) : ""; };
    const auto bone = [&](const pcstr key) {
        const u16 id = model.LL_BoneID(word(key));
        if (id == BI_NONE)
        {
            Msg("! [%s] %s: the model has no bone '%s'", section, key, word(key));
            whole = false;
        }
        return id;
    };

    const pcstr gun = word("wpn_section");
    if (!*gun || !pSettings->section_exist(gun) || !pSettings->line_exist(gun, "ammo_class"))
    {
        Msg("! [%s] wpn_section: '%s' is no section of a gun", section, gun);
        whole = false;
    }

    TurretDef def;
    def.gun = gun;
    def.bones = {bone("rotate_x_bone"), bone("rotate_y_bone"), bone("fire_bone")};
    def.slew = {
        .slowest = config.read_if_exists<float>(section, "min_gun_speed", g_mounted_guns->slowest),
        .fastest = config.read_if_exists<float>(section, "max_gun_speed", g_mounted_guns->fastest),
        .slack = PI,
    };
    return whole ? std::optional(def) : std::nullopt;
}

xr_vector<u16> share_turrets(const std::span<const shared_str> named, const std::span<const shared_str> turrets)
{
    xr_vector<u16> given(named.size(), no_turret);
    xr_vector<bool> taken(turrets.size(), false);
    const auto give = [&](const size_t gunner, const auto& suits) {
        for (size_t i = 0; i < turrets.size(); ++i)
        {
            if (taken[i] || !suits(turrets[i]))
                continue;
            taken[i] = true;
            given[gunner] = u16(i);
            return;
        }
    };
    for (size_t gunner = 0; gunner < named.size(); ++gunner)
    {
        if (named[gunner].size())
            give(gunner, [&](const shared_str& turret) { return turret == named[gunner]; });
    }
    for (size_t gunner = 0; gunner < named.size(); ++gunner)
    {
        if (!named[gunner].size())
            give(gunner, [](const shared_str&) { return true; });
    }
    return given;
}
