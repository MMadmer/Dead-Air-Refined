// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What happens to weapons, grenades and things, told to the scripts of mods (base/ModEvents.h). On the game's thread;
// what flies or goes off is told at the end of the frame.
#pragma once

#include "xrCore/xrCore.h"

class CInventoryItem;
class CWeapon;
class IGameObject;

namespace item_events
{
// So many shots of one frame, the first of them of this ammunition.
void fired(const CWeapon& weapon, const shared_str& ammo, int shots);
void reload(const CWeapon& weapon, bool starts);
void fire_mode_changed(const CWeapon& weapon, int mode);
void launcher_switched(const CWeapon& weapon, bool on);

void grenade_thrown(const IGameObject* grenade, const IGameObject* thrower);
void bolt_thrown(const IGameObject* bolt, const IGameObject* thrower);
// `who` is the id of whoever answers for it.
void explosion(const IGameObject* what, u16 who, const Fvector& place, float radius);

// False: a script refused.
[[nodiscard]] bool may_take(const IGameObject& who, const CInventoryItem& item);
[[nodiscard]] bool may_lend(const IGameObject& who, const CInventoryItem& item);
void used(const IGameObject& who, const CInventoryItem& item);
} // namespace item_events
