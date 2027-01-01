// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "player/BeamMotion.h"

#include "base/tuned_number.h"
#include "xrCore/Tuning.h"

namespace
{
struct BeamKey
{
    pcstr key;
    float BeamMotion::* number;
    float least, most;
    bool angle{};
};
constexpr BeamKey beam_keys[]{
    {"beam_lag", &BeamMotion::lag_limit, 0.1f, 30.f, true},
    {"beam_lag_rate", &BeamMotion::lag_rate_min, 0.5f, 60.f},
    {"beam_spring", &BeamMotion::spring, 1.f, 60.f},
    {"beam_damping", &BeamMotion::damping, 0.05f, 0.95f},
    {"beam_sway_walk", &BeamMotion::sway_walk, 0.f, 10.f},
    {"beam_sway_run", &BeamMotion::sway_run, 0.f, 10.f},
    {"beam_sway_up", &BeamMotion::sway_up, 0.f, 5.f},
    {"beam_breath_speed", &BeamMotion::breath_speed, 0.f, 10.f},
    {"beam_breath_pitch", &BeamMotion::breath_pitch, 0.f, 5.f, true},
    {"beam_breath_heading", &BeamMotion::breath_heading, 0.f, 5.f, true},
    {"beam_landing", &BeamMotion::landing_dip, 0.f, 15.f, true},
    {"beam_landing_hard", &BeamMotion::landing_dip_hard, 0.f, 15.f, true},
};

// As it is written, in degrees.
struct HandLampBeamData
{
    BeamMotion usual;

    void Read(const Tuning::Section& in)
    {
        for (const BeamKey& one : beam_keys)
            in(usual.*one.number, one.key, one.least, one.most);
    }
};
const Tuning::Table<HandLampBeamData> g_hand_lamp_beam{"engine_hand_lamp_beam"};
} // namespace

void BeamMotion::Load(const CInifile& ini, const pcstr section)
{
    for (const BeamKey& one : beam_keys)
    {
        const float written =
            tuned_number(ini, section, one.key, g_hand_lamp_beam->usual.*one.number, one.least, one.most);
        this->*one.number = one.angle ? deg2rad(written) : written;
    }
}
