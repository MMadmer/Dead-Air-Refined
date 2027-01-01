// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The mods are asked before a window of things opens and before a thing is put on (base/ModEvents.h): before_inventory,
// before_trade, before_search, before_wear. They come before the functions of the game's scripts that play the scene of it
// (_G.da_before_inventory and the others).
#pragma once

class CGameObject;

namespace window_events
{
// False: a handler refused.
[[nodiscard]] bool may_open_bag();
// Null: there is nobody to ask about.
[[nodiscard]] bool may_trade(const CGameObject* partner);
// A body, somebody alive who shares his things, or a box.
[[nodiscard]] bool may_search(const CGameObject* searched);
[[nodiscard]] bool may_wear(const CGameObject& thing, u16 slot);
} // namespace window_events
