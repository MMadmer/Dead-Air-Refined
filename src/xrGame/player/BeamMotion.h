// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How the beam of the player's lamp moves against his look (CTorch::UpdateBeam), in radians and seconds. A lamp may have
// numbers of its own in its section, there in degrees (docs/dead-air/MODDING.md, "How the player handles"); what it does not
// say stands in configs\engine\hand_lamp.ltx.
#pragma once

class CInifile;

struct BeamMotion
{
    float lag_limit{};
    float lag_rate_min{};
    float spring{};
    float damping{};
    float sway_walk{};
    float sway_run{};
    float sway_up{};
    float breath_speed{};
    float breath_pitch{};
    float breath_heading{};
    float landing_dip{};
    float landing_dip_hard{};

    void Load(const CInifile& ini, pcstr section);
};
