#include "stdafx.h"

#include "EngineAPI.h"

#include "Include/xrAPI/xrAPI.h"

#include "xrScriptEngine/ScriptExporter.hpp"
#include "xrScriptEngine/script_space.hpp"

EngineGlobalEnvironment GEnv{};

bool is_enough_address_space_available()
{
    SYSTEM_INFO system_info;
    GetSystemInfo(&system_info);
    return (*(u32*)&system_info.lpMaximumApplicationAddress) > 0x90000000;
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
