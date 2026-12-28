// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"

#include "xrInterface/Views/Inventory/UIThingCell.h"
#include "xrScriptEngine/ScriptExporter.hpp"

void CUIThingCell::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CUIThingCell, CUIStatic>("CUIThingCell")
            .def("ShowObject", &CUIThingCell::ShowObject)
            .def("ShowSection", &CUIThingCell::ShowSection)
            .def("Clear", &CUIThingCell::Clear)
            .def("SetCount", &CUIThingCell::SetCount)
            .def("SetGain", &CUIThingCell::SetGain)
            .def("SetDim", &CUIThingCell::SetDim)
    ];
}
