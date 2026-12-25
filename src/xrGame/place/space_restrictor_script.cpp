#include "pch_script.h"

#include "object/space_restrictor.h"
#include "object/GameObject.h"

void CSpaceRestrictor::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CSpaceRestrictor, CGameObject>("CSpaceRestrictor")
            .def(constructor<>())
    ];
}
