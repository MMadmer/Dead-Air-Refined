// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "ai/monsters/creature_part.h"
#include "ai/monsters/parts/fake_death.h"
#include "ai/monsters/parts/heavy_step.h"
#include "ai/monsters/parts/pack_scenes.h"
#include "ai/monsters/parts/stomp.h"

namespace CreatureParts
{
namespace
{
template <class Part>
xr_unique_ptr<CreaturePart> make(CBaseMonster& body)
{
    return xr_unique_ptr<CreaturePart>(xr_new<Part>(body));
}

constexpr Kind kinds[] = {
    {"fake_death", make<FakeDeath>},
    {"heavy_step", make<HeavyStep>},
    {"pack_scenes", make<PackScenes>},
    {"stomp", make<Stomp>},
};
} // namespace

std::span<const Kind> all() { return kinds; }

const Kind* find(std::string_view name)
{
    const auto found = std::ranges::find(kinds, name, &Kind::name);
    return found == std::end(kinds) ? nullptr : found;
}
} // namespace CreatureParts
