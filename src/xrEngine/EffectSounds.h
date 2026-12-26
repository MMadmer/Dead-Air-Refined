// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The sounds that particles of effects are heard with.
#pragma once

#include "xrEffects/Play/Player.h"
#include "xrSound/Sound.h"

#include <map>
#include <string>
#include <unordered_map>
#include <vector>

class EffectSounds
{
    struct Going
    {
        ref_sound sound;
        effects::Handle whose;
        bool repeats;
        bool ends = false;
    };
    std::map<std::string, std::vector<ref_sound>, std::less<>> m_known; // of a name: itself and those with a number after it
    std::unordered_map<u32, Going> m_going;                              // by the tickets of their particles

    const std::vector<ref_sound>& takes_of(std::string_view name);

public:
    // After a tick.
    void Take(const effects::Player& player);
};
