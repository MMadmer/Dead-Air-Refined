#pragma once

#include "alife_space.h"
#include "xrCore/xrstring.h"

//личное отношение (благосклонность) одного персонажа к другому -
//величина от -100< (крайне враждебное) до >100 (очень дрюжелюбное)
using CHARACTER_GOODWILL = int;
#define NO_GOODWILL -type_max<CHARACTER_GOODWILL>
#define NEUTRAL_GOODWILL CHARACTER_GOODWILL(0)

using CHARACTER_CLASS = shared_str;
#define NO_CHARACTER_CLASS nullptr

//репутация персонажа - величина от -100 (очень плохой, беспредельщик)
//до 100 (очень хороший, благородный)
using CHARACTER_REPUTATION_VALUE = int;
#define NO_REPUTATION -type_max<CHARACTER_REPUTATION_VALUE>
#define NEUTAL_REPUTATION 0

//ранг персонажа - величина от 0 (совсем неопытный)
//до >100 (очень опытный)
using CHARACTER_RANK_VALUE = int;
#define NO_RANK -type_max<CHARACTER_RANK_VALUE>

using CHARACTER_COMMUNITY_ID = shared_str;
#define NO_COMMUNITY_ID CHARACTER_COMMUNITY_ID(nullptr)

using CHARACTER_COMMUNITY_INDEX = int;
#define NO_COMMUNITY_INDEX CHARACTER_COMMUNITY_INDEX(-1)
