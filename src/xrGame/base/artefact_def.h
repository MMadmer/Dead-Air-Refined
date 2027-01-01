// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the configuration says of an artefact's section, read once and shared by every artefact of it. An artefact keeps of
// its own only the numbers a script may change (artefact_overrides.h).
#pragma once

#include "base/hit_immunity.h"

#include <array>

// What an artefact changes of its owner every second he wears it.
struct ArtefactPowers
{
    float health{};
    float radiation{};
    float satiety{};
    float power{};
    float bleeding{};
};

struct ArtefactDef
{
    // One of the stages an artefact goes through on its way to an anomaly.
    struct Stage
    {
        float time{}; // s
        shared_str sound;
        Fcolor color{0.f, 0.f, 0.f, 1.f}; // of its light
        float range{};
        shared_str particles;
        shared_str motion;
    };

    enum StageOrder : u32
    {
        Starting,
        Flying,
        Waiting,
        Spawning,
        StageCount
    };

    struct Glow
    {
        bool on{};
        bool shadow{};
        Fcolor color{0.f, 0.f, 0.f, 1.f};
        float range{};
    };

    // What gives away an artefact that keeps out of sight.
    struct Sign
    {
        shared_str particles;
        shared_str bone;
        shared_str sound;
    };

    struct Anomaly
    {
        shared_str section;
        float radius{};
        float power{};
    };

    ArtefactDef(const CInifile& ini, const shared_str& section);

    // Whether an owner may turn it into an anomaly.
    [[nodiscard]] bool becomes_anomaly() const { return anomaly.section.size() != 0; }
    // Whether it acts on who wears it: one that lives by a battery is idle without.
    [[nodiscard]] bool works(bool has_battery) const { return has_battery || !use_energy; }

    shared_str particles; // all the time it lies on the ground
    Glow glow; // as long
    ArtefactPowers powers;
    float carry_weight{}; // kg its owner carries more
    CHitImmunity immunities; // the share of a hit it takes on itself
    u8 rank{}; // of the detectors that find it
    bool use_energy{}; // it lives by the battery in the slot of batteries
    bool hides{}; // it can keep out of sight, and be led along a path (parts/hiding_part.h)
    Sign sign;
    Anomaly anomaly;
    std::array<Stage, StageCount> stages;
};
