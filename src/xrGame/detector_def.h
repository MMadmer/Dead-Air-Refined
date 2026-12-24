// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the configuration says of a detector's section, or of a lamp's that is held like one, read once and shared by every
// item of it.
#pragma once

#include "section_defs.h"

struct DetectorDef
{
    struct Lamp
    {
        bool on{}; // it has one
        bool spot{};
        shared_str bone; // of the model, while it lies in the world
        bool in_hands_only{};
        bool lit_once_up{}; // by the end of the motion it is shown with, not by its beginning
        bool out_on_the_way_down{}; // by the beginning of the motion it is put away with, not by its end
        bool by_torch{}; // the torch its owner wears shines in its place while that burns
    };

    DetectorDef(const CInifile& ini, const shared_str& section);

    float reach{}; // m
    float reveal_reach{}; // m, an artefact that keeps out of sight comes out nearer than this
    float wear{}; // of the condition, each time it is taken out
    Lamp lamp;
    bool aims{}; // it has a pose of its own while the weapon in the other hand aims
    shared_str particles; // empty: none
    shared_str particles_bone;
    bool world_particles{};
    bool hud_particles{};
};
