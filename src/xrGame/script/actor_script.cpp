////////////////////////////////////////////////////////////////////////////
//	Module 		: actor_script.cpp
//	Created 	: 17.01.2008
//  Modified 	: 17.01.2008
//	Author		: Dmitriy Iassenev
//	Description : actor script export
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"

#include "player/Actor.h"
#include "player/ActorCondition.h"
#include "place/level_changer.h"
#include "object/GameObject.h"

void CActor::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CActor, CGameObject>("CActor")
            .def(constructor<>())
            .def("conditions", &CActor::conditions),
        class_<CLevelChanger, CGameObject>("CLevelChanger")
            .def(constructor<>())
    ];
}
