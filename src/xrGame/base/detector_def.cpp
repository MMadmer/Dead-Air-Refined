// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "base/detector_def.h"
#include "base/section_reader.h"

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
