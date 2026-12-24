#include "stdafx.h"

#include "EngineAPI.h"

#include "Include/xrAPI/xrAPI.h"

#include "xrScriptEngine/ScriptExporter.hpp"
#include "xrScriptEngine/script_space.hpp"

EngineGlobalEnvironment GEnv{};

// (A question of the scripts of a 32-bit game.)
bool is_enough_address_space_available()
{
    return true;
}

struct EngineAPIExport
{
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

void EngineAPIExport::script_register(lua_State* luaState)
{
    using namespace luabind;
    module(luaState)
    [
        def("is_enough_address_space_available", &is_enough_address_space_available),
        def("xrRender_test_r2_hw", +[](){ return true; })
    ];
}
