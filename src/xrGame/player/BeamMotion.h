// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How the beam of the player's lamp moves against his look (CTorch::UpdateBeam), in radians and seconds. A lamp may have
// numbers of its own in its section, there in degrees (docs/dead-air/MODDING.md, "How the player handles").
#pragma once

class CInifile;

struct BeamMotion
{
    float lag_limit{deg2rad(5.f)};    // the widest lag behind a turn
    float lag_rate_min{4.f};          // how fast the beam catches up for any keys, 1/s
    float spring{16.f};               // the spring's own rate, 1/s: at rest a third of a second after a turn
    float damping{0.6f};              // under a tenth of the lag swings past the look
    float sway_walk{1.2f};            // sideways, of the camera bobbing's amplitude: 0.4 degrees at a walk
    float sway_run{2.4f};             // 0.9 degrees at a run
    float sway_up{0.6f};              // up and down, of the sideways sway
    float breath_speed{1.5f};         // a breath in 4 s
    float breath_pitch{deg2rad(0.14f)};
    float breath_heading{deg2rad(0.1f)};
    float landing_dip{deg2rad(1.2f)}; // the depth of the dip of a landing
    float landing_dip_hard{deg2rad(2.5f)};

    void Load(const CInifile& ini, pcstr section);
};
