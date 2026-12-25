// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"
#include "item/item_kinds.h"

#include "item/ExplosiveItem.h"
#include "item/InventoryBox.h"
#include "item/WeaponAmmo.h"
#include "object/parts/object_kind_script.h"
#include "item/Explosive.h"
#include "object/GameObject.h"

void ItemClasses::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CWeaponAmmo, CGameObject>("CWeaponAmmo")
            .def(constructor<>()),
        class_<CInventoryBox, CGameObject>("CInventoryBox")
            .def(constructor<>()),
        class_<CExplosiveItem, bases<CGameObject, CExplosive>>("CExplosiveItem")
            .def(constructor<>())
    ];

    register_kinds<CGameObject, CMedkit, CAntirad, CFoodItem, CBottleItem, CStalkerOutfit, CScope, CSilencer,
        CGrenadeLauncher>(luaState);
    register_kinds<bases<CGameObject, CExplosive>, CF1, CRGD5>(luaState);
}
