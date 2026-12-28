// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Model/Map.h"

class SGameTaskObjective;

namespace sources
{
// What the maps tell of a task or of a step of it under the cursor.
ui::MapCard card_of(const SGameTaskObjective& step);
} // namespace sources
