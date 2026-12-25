// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "item/CustomOutfit.h"
#include "item/Grenade.h"
#include "item/inventory_item_object.h"
#include "object/parts/fragile_part.h"
#include "base/parts/object_kind.h"
#include "xrScriptEngine/ScriptExporter.hpp"
#include "item/Explosive.h"
#include "object/GameObject.h"

// The items the game has class ids and script names for, whose sections say all there is to tell of them.
using CMedkit = ObjectKind<CEatableItemObject, "CMedkit">;
using CAntirad = ObjectKind<CEatableItemObject, "CAntirad">;
using CFoodItem = ObjectKind<CEatableItemObject, "CFoodItem">;
using CBottleItem = ObjectKind<WithParts<CEatableItemObject, Parts::Fragile>, "CBottleItem">;

using CScientificOutfit = ObjectKind<CCustomOutfit, "CScientificOutfit">;
using CStalkerOutfit = ObjectKind<CCustomOutfit, "CStalkerOutfit">;
using CMilitaryOutfit = ObjectKind<CCustomOutfit, "CMilitaryOutfit">;
using CExoOutfit = ObjectKind<CCustomOutfit, "CExoOutfit">;

using CScope = ObjectKind<CInventoryItemObject, "CScope">;
using CSilencer = ObjectKind<CInventoryItemObject, "CSilencer">;
using CGrenadeLauncher = ObjectKind<CInventoryItemObject, "CGrenadeLauncher">;

using CF1 = ObjectKind<CGrenade, "CF1">;
using CRGD5 = ObjectKind<CGrenade, "CRGD5">;

// The items as scripts see them, those with a class of their own among them.
struct ItemClasses
{
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject, CExplosive);
};
