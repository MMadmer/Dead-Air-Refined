#include "pch_script.h"

#include "psy_dog.h"

void CPsyDog::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CPsyDog, CGameObject>("CPsyDog")
            .def(constructor<>())
    ];
}

void CPsyDogPhantom::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CPsyDogPhantom, CGameObject>("CPsyDogPhantom")
            .def(constructor<>())
    ];
}
