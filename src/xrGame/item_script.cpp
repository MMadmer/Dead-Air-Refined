// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"
#include "item_kinds.h"

#include "ExplosiveItem.h"
#include "InventoryBox.h"
#include "WeaponAmmo.h"
#include "parts/object_kind_script.h"
#include "Explosive.h"
#include "GameObject.h"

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
