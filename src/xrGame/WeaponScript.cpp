#include "pch_script.h"

#include "WeaponAutomaticShotgun.h"
#include "WeaponBinoculars.h"
#include "WeaponKnife.h"
#include "WeaponRG6.h"
#include "WeaponRPG7.h"
#include "WeaponSVD.h"
#include "WeaponShotgun.h"
#include "parts/object_kind_script.h"
#include "weaponBM16.h"
#include "weapon_kinds.h"
#include "GameObject.h"
#include "Weapon.h"
#include "WeaponMagazined.h"
#include "WeaponMagazinedWGrenade.h"

void CWeapon::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CWeapon, CGameObject>("CWeapon")
            .def(constructor<>())
            .def("can_kill", (bool (CWeapon::*)() const)&CWeapon::can_kill)
    ];
}

void CWeaponMagazined::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CWeaponMagazined, CWeapon>("CWeaponMagazined")
            .def(constructor<>())
    ];

    register_kinds<CWeaponMagazined, CWeaponFORT, CWeaponHPSA, CWeaponPM, CWeaponUSP45, CWeaponWalther, CWeaponSVU,
        CWeaponFN2000, CWeaponVintorez, CWeaponLR300, CWeaponVal>(luaState);
}

void CWeaponMagazinedWGrenade::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CWeaponMagazinedWGrenade, CWeaponMagazined>("CWeaponMagazinedWGrenade")
            .def(constructor<>())
    ];

    register_kinds<CWeaponMagazinedWGrenade, CWeaponAK74, CWeaponGroza>(luaState);
}

void CWeaponBinoculars::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CWeaponBinoculars, CWeaponMagazined>("CWeaponBinoculars")
            .def(constructor<>())
    ];
}

void CWeaponShotgun::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
        [
            class_<CWeaponShotgun, CWeaponMagazined>("CWeaponShotgun")
                .def(constructor<>())
        ];
}

void CWeaponBM16::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CWeaponBM16, CWeaponShotgun>("CWeaponBM16")
            .def(constructor<>())
    ];
}

void CWeaponKnife::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CWeaponKnife, CWeapon>("CWeaponKnife")
            .def(constructor<>())
    ];
}

void CWeaponRPG7::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CWeaponRPG7, CWeaponMagazined>("CWeaponRPG7")
            .def(constructor<>())
    ];
}

void CWeaponSVD::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CWeaponSVD, CWeaponMagazined>("CWeaponSVD")
            .def(constructor<>())
    ];
}

void CWeaponAutomaticShotgun::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CWeaponAutomaticShotgun, CWeaponMagazined>("CWeaponAutomaticShotgun")
            .def(constructor<>())
    ];
}

void CWeaponRG6::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CWeaponRG6, CWeaponShotgun>("CWeaponRG6")
            .def(constructor<>())
    ];
}
