// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "player/BeamMotion.h"

#include "base/tuned_number.h"

void BeamMotion::Load(const CInifile& ini, const pcstr section)
{
    const auto number = [&](pcstr key, float usual, float least, float most)
    {
        return tuned_number(ini, section, key, usual, least, most);
    };
    const auto angle = [&](pcstr key, float usual, float least, float most) { return deg2rad(number(key, usual, least, most)); };

    lag_limit = angle("beam_lag", 5.f, 0.1f, 30.f);
    lag_rate_min = number("beam_lag_rate", 4.f, 0.5f, 60.f);
    spring = number("beam_spring", 16.f, 1.f, 60.f);
    damping = number("beam_damping", 0.6f, 0.05f, 0.95f);
    sway_walk = number("beam_sway_walk", 1.2f, 0.f, 10.f);
    sway_run = number("beam_sway_run", 2.4f, 0.f, 10.f);
    sway_up = number("beam_sway_up", 0.6f, 0.f, 5.f);
    breath_speed = number("beam_breath_speed", 1.5f, 0.f, 10.f);
    breath_pitch = angle("beam_breath_pitch", 0.14f, 0.f, 5.f);
    breath_heading = angle("beam_breath_heading", 0.1f, 0.f, 5.f);
    landing_dip = angle("beam_landing", 1.2f, 0.f, 15.f);
    landing_dip_hard = angle("beam_landing_hard", 2.5f, 0.f, 15.f);
}
