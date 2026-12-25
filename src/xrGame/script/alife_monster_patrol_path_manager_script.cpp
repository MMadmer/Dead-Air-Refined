////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_monster_patrol_path_manager_script.cpp
//	Created 	: 02.11.2005
//  Modified 	: 22.11.2005
//	Author		: Dmitriy Iassenev
//	Description : ALife monster patrol path manager class script export
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"

#include "alife/alife_monster_patrol_path_manager.h"
#include "xrAICore/Navigation/PatrolPath/patrol_path.h"
#include "xrScriptEngine/script_enum.hpp"

void CALifeMonsterPatrolPathManager::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CALifeMonsterPatrolPathManager>("CALifeMonsterPatrolPathManager")
            .def("path", (void (CALifeMonsterPatrolPathManager::*)(LPCSTR))(&CALifeMonsterPatrolPathManager::path))
            .def("start_type", +[](CALifeMonsterPatrolPathManager* self, const EPatrolStartType& type)
            {
                if (script_value_known("CALifeMonsterPatrolPathManager : start_type", type,
                        { ePatrolStartTypeFirst, ePatrolStartTypeLast, ePatrolStartTypeNearest,
                            ePatrolStartTypePoint }))
                    self->start_type(type);
            })
            .def("start_type", (const EPatrolStartType& (CALifeMonsterPatrolPathManager::*)() const)(
                                &CALifeMonsterPatrolPathManager::start_type))
            .def("route_type", +[](CALifeMonsterPatrolPathManager* self, const EPatrolRouteType& type)
            {
                if (script_value_known("CALifeMonsterPatrolPathManager : route_type", type,
                        { ePatrolRouteTypeStop, ePatrolRouteTypeContinue }))
                    self->route_type(type);
            })
            .def("route_type", (const EPatrolRouteType& (CALifeMonsterPatrolPathManager::*)() const)(
                                &CALifeMonsterPatrolPathManager::route_type))
            .def("actual", &CALifeMonsterPatrolPathManager::actual)
            .def("completed", &CALifeMonsterPatrolPathManager::completed)
            .def("start_vertex_index", &CALifeMonsterPatrolPathManager::start_vertex_index)
            .def("use_randomness", (void (CALifeMonsterPatrolPathManager::*)(const bool&))(
                                       &CALifeMonsterPatrolPathManager::use_randomness))
            .def("use_randomness", (bool (CALifeMonsterPatrolPathManager::*)() const)(
                                       &CALifeMonsterPatrolPathManager::use_randomness))
            .def("target_game_vertex_id", &CALifeMonsterPatrolPathManager::target_game_vertex_id)
            .def("target_level_vertex_id", &CALifeMonsterPatrolPathManager::target_level_vertex_id)
            .def("target_position", +[](const CALifeMonsterPatrolPathManager* self) { return self->target_position(); })
    ];
}
