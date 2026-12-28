// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The ground of the life out of the game graph, the terrains and the ways of the simulation that is up.
#pragma once

#include "xrCore/_vector3d.h"

#include "xrLife/Map.h"
#include "xrLife/Rules.h"
#include "xrLife/Team.h"

#include <memory>

namespace LifeMap
{
// On the primary thread, once the objects are registered; distances are worked out by the background
// (life::Map::finish).
[[nodiscard]] std::shared_ptr<const life::Map> Build(const life::Rules& rules);

// The place somebody stands at: the nearest one of the level of `vertex` within a hundred metres; none on the way.
[[nodiscard]] life::Index PlaceAt(const life::Map& map, life::Index vertex, const Fvector& position);

// The threads of the engine, lent to the core.
class Workers final : public life::Team
{
    void go(size_t count, const void* context, Run* run) override;
};
} // namespace LifeMap
