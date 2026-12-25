// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "item/WeaponCustomPistol.h"
#include "item/WeaponMagazined.h"
#include "item/WeaponMagazinedWGrenade.h"
#include "item/WeaponPistol.h"
#include "base/parts/object_kind.h"

// The weapons the game has class ids and script names for, whose sections say all there is to tell of them.
using CWeaponFORT = ObjectKind<CWeaponPistol, "CWeaponFORT">;
using CWeaponHPSA = ObjectKind<CWeaponPistol, "CWeaponHPSA">;
using CWeaponPM = ObjectKind<CWeaponPistol, "CWeaponPM">;
using CWeaponUSP45 = ObjectKind<CWeaponPistol, "CWeaponUSP45">;
using CWeaponWalther = ObjectKind<CWeaponPistol, "CWeaponWalther">;
using CWeaponSVU = ObjectKind<CWeaponCustomPistol, "CWeaponSVU">;
// How loud a shot is for whoever hears it is the kind's.
using CWeaponFN2000 = ObjectKind<CWeaponMagazined, "CWeaponFN2000", SOUND_TYPE_WEAPON_SNIPERRIFLE>;
using CWeaponVintorez = ObjectKind<CWeaponMagazined, "CWeaponVintorez", SOUND_TYPE_WEAPON_SNIPERRIFLE>;
using CWeaponLR300 = ObjectKind<CWeaponMagazined, "CWeaponLR300", SOUND_TYPE_WEAPON_SUBMACHINEGUN>;
using CWeaponVal = ObjectKind<CWeaponMagazined, "CWeaponVal", SOUND_TYPE_WEAPON_SUBMACHINEGUN>;
using CWeaponAK74 = ObjectKind<CWeaponMagazinedWGrenade, "CWeaponAK74", SOUND_TYPE_WEAPON_SUBMACHINEGUN>;
using CWeaponGroza = ObjectKind<CWeaponMagazinedWGrenade, "CWeaponGroza", SOUND_TYPE_WEAPON_SUBMACHINEGUN>;
