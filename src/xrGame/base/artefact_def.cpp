// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "base/artefact_def.h"
#include "base/section_reader.h"
#include "xrMaterialSystem/GameMtlLib.h"

namespace
{
float number_at(pcstr list, int place)
{
    string256 item;
    return float(atof(_GetItem(list, place, item)));
}

shared_str name_at(pcstr list, int place)
{
    string256 item;
    pstr name = _GetItem(list, place, item);
    if (*name == '"')
        ++name;
    if (const size_t length = xr_strlen(name); length && name[length - 1] == '"')
        name[length - 1] = 0;
    return name;
}

// time, sound, red, green, blue, range of the light, particles, motion
ArtefactDef::Stage read_stage(pcstr list)
{
    ArtefactDef::Stage stage;
    if (_GetItemCount(list) != 8)
        return stage;
    stage.time = number_at(list, 0);
    stage.sound = name_at(list, 1);
    stage.color.set(number_at(list, 2), number_at(list, 3), number_at(list, 4), 1.f);
    stage.range = number_at(list, 5);
    stage.particles = name_at(list, 6);
    stage.motion = name_at(list, 7);
    return stage;
}
} // namespace

ArtefactDef::ArtefactDef(const CInifile& ini, const shared_str& section)
{
    const SectionReader read(ini, section);

    read(particles, "particles");
    read(glow.on, "lights_enabled");
    read(glow.shadow, "idle_light_shadow");
    read(glow.color, "trail_light_color");
    read(glow.range, "trail_light_range");

    read(powers.health, "health_restore_speed");
    read(powers.radiation, "radiation_restore_speed");
    read(powers.satiety, "satiety_restore_speed");
    read(powers.power, "power_restore_speed");
    read(powers.bleeding, "bleeding_restore_speed");
    read(carry_weight, "additional_inventory_weight");
    read(rank, "af_rank");
    read(use_energy, "use_energy");

    if (const pcstr shares = read.text("hit_absorbation_sect"); ini.section_exist(shares))
    {
        // Shadow of Chernobyl counts what is let through, the later games what is taken.
        immunities.LoadImmunities(shares, &ini, GMLib.GetLibraryVersion() <= GAMEMTL_VERSION_SOC);
    }

    read(hides, "can_be_controlled");
    read(sign.particles, "det_show_particles");
    read(sign.bone, "particles_bone");
    read(sign.sound, "det_show_snd");

    // section, radius, power
    const pcstr becomes = ini.read_if_exists<pcstr>("artefact_spawn_zones", section.c_str(), "");
    if (_GetItemCount(becomes) == 3)
        anomaly = {name_at(becomes, 0), number_at(becomes, 1), number_at(becomes, 2)};
    else if (*becomes)
        Msg("! [artefact_spawn_zones] %s: a section, a radius and a power are expected", section.c_str());

    if (const pcstr sequence = read.text("artefact_activation_seq"); ini.section_exist(sequence))
    {
        constexpr pcstr names[]{"starting", "flying", "idle_before_spawning", "spawning"};
        static_assert(std::size(names) == StageCount);
        for (u32 number = 0; number < StageCount; ++number)
            stages[number] = read_stage(ini.read_if_exists<pcstr>(sequence, names[number], ""));
    }
}
