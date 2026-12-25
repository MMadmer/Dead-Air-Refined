////////////////////////////////////////////////////////////////////////////
//  Module      : xrServer_Objects_ALife_Smartcovers_script.cpp
//  Created     : 18.12.2008
//  Modified    : 18.12.2008
//  Author      : Plichko Alexander
//  Description : Server smartcovers for ALife simulator, script export
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"

#include "xrServer_Objects_Alife_Smartcovers.h"
#include "xrServer_script_macroses.h"
#include "script_game_object.h"
#include "xrServerEntities/xrServer_Object_Base.h"
#include "xrServerEntities/xrServer_Objects_ALife.h"

void CSE_SmartCover::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        luabind_class_dynamic_alife1(CSE_SmartCover, "cse_smart_cover", CSE_ALifeDynamicObject)
            .def("description", &CSE_SmartCover::description)
            .def("set_available_loopholes", &CSE_SmartCover::set_available_loopholes)
            .def("set_loopholes_table_checker", +[](CSE_SmartCover*, const luabind::object&) {}) // the level editor's
    ];
}
