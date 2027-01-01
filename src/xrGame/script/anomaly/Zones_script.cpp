// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "pch_script.h"

#include "place/ZoneCampfire.h"
#include "place/anomaly/Zones.h"
#include "object/GameObject.h"

void CMosquitoBald::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CMosquitoBald, CGameObject>("CMosquitoBald")
            .def(constructor<>()),
        class_<CTorridZone, CGameObject>("CTorridZone")
            .def(constructor<>()),
        class_<CMincer, CGameObject>("CMincer")
            .def(constructor<>()),
        class_<CRadioactiveZone, CGameObject>("CRadioactiveZone")
            .def(constructor<>()),
        class_<CHairsZone, CGameObject>("CHairsZone")
            .def(constructor<>()),
        class_<CAmebaZone, CGameObject>("CAmebaZone")
            .def(constructor<>()),
        class_<CNoGravityZone, CGameObject>("CNoGravityZone")
            .def(constructor<>()),
        class_<CZoneCampfire, CGameObject>("CZoneCampfire")
            .def(constructor<>())
            .def("turn_on", &CZoneCampfire::turn_on_script)
            .def("turn_off", &CZoneCampfire::turn_off_script)
            .def("is_on", &CZoneCampfire::is_on)
            .def("is_remembered", &CZoneCampfire::is_remembered)
            .def("can_turn_on", &CZoneCampfire::can_turn_on)
    ];
}
