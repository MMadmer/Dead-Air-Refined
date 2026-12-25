////////////////////////////////////////////////////////////////////////////
//	Module 		: client_spawn_manager_script.cpp
//	Created 	: 08.10.2004
//  Modified 	: 08.10.2004
//	Author		: Dmitriy Iassenev
//	Description : Client spawn manager script export
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"

#include "object/client_spawn_manager.h"
#include "object/script_game_object.h"
#include "base/alife_space.h"

void CClientSpawnManager::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CClientSpawnManager>("client_spawn_manager")
            .def("add",
                (void (CClientSpawnManager::*)(ALife::_OBJECT_ID, ALife::_OBJECT_ID,
                    const luabind::functor<void>&, const luabind::object&))(&CClientSpawnManager::add))
            .def("add", (void (CClientSpawnManager::*)(ALife::_OBJECT_ID, ALife::_OBJECT_ID,
                            const luabind::functor<void>&))(&CClientSpawnManager::add))
            .def("remove", (void (CClientSpawnManager::*)(ALife::_OBJECT_ID, ALife::_OBJECT_ID))(
                               &CClientSpawnManager::remove))
    ];
}
