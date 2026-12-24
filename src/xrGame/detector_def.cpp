// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "detector_def.h"
#include "section_reader.h"

DetectorDef::DetectorDef(const CInifile& ini, const shared_str& section)
{
    const SectionReader read(ini, section);

    read(reach, "af_radius");
    read(reveal_reach, "af_vis_radius");
    read(wear, "decay_rate");

    read(lamp.on, "light_enabled");
    read(lamp.spot, "light_spot");
    read(lamp.bone, "light_bone");
    read(lamp.in_hands_only, "light_hud_only");
    lamp.lit_once_up = lamp.out_on_the_way_down = lamp.on;
    read(lamp.lit_once_up, "light_enable_from_idle");
    read(lamp.out_on_the_way_down, "light_disable_from_idle");

    // The game's own lamps are known by their names: their sections come from before the key.
    const std::string_view name = read.section();
    lamp.by_torch = name == "device_flashlight" || name.starts_with("device_glowstick");
    read(lamp.by_torch, "light_by_torch");

    const pcstr hud = read.text("hud");
    aims = *hud && ini.line_exist(hud, "anm_zoom");

    read(world_particles, "particles_enabled");
    read(hud_particles, "hud_particles_enabled");
    read(particles, "particles");
    if (!xr_strcmp(particles, "none"))
        particles = nullptr;
    read(particles_bone, "particles_bone");
}
