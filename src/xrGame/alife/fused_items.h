// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/xrstring.h"

class CSE_ALifeDynamicObject;

// An item and its container written as one item (docs/dead-air/CONTAINERS.md, Fused items). The simulation takes such a
// pair apart (CALifeSimulatorBase::settle_items); here is what the two get of it.
namespace fused_items
{
// The state the pair had goes to the item that lies inside: the condition, the custom data, the story, the upgrades and
// what the game's scripts keep of it, its weight less the container's. The place in the world goes to the container.
void hand_over(CSE_ALifeDynamicObject& pair, CSE_ALifeDynamicObject& item, CSE_ALifeDynamicObject& container);
} // namespace fused_items
