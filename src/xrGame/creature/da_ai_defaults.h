// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "creature/da_ai_profile.h"
#include "xrCore/Tuning.h"

// What a key of configs\dead_air_x64_ai.ltx is worth where no section has it stands in configs\engine\npc_*.ltx under the
// same name. A struct of such values names its keys once, for both readings.
namespace DaAi
{
template <typename T>
void read_default(const Tuning::Section& in, pcstr key, T& value)
{
    in(value, key);
}

inline void read_default(const Tuning::Section& in, pcstr key, Range& range)
{
    Fvector2 pair{};
    in(pair, key);
    range = {pair.x, pair.y};
}
} // namespace DaAi
