// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How the things lie in the cells of a belt.
#pragma once

#include "base/inventory_space.h"

namespace item_room
{
// The larger one is laid first.
[[nodiscard]] bool greater(PIItem left, PIItem right);
// Whether the item has room beside those already there.
[[nodiscard]] bool fits(TIItemContainer items, PIItem item, int width, int height);
} // namespace item_room
