#pragma once

#include "xrScriptEngine.hpp"

using ScriptTimeGlobalFunc = u32(__cdecl*)();

extern ScriptTimeGlobalFunc script_time_global_impl;
extern ScriptTimeGlobalFunc script_time_global_async_impl;
