// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrEngine/Accessibility.h"

class CActor;
class CGameObject;

// Who or what an object is to the player, for the colours of the scene and for the narrator. What somebody wears or holds is
// what he is; a body that can be gone through is a thing.
[[nodiscard]] SceneMark who_is(CGameObject& object, const CActor& player);
