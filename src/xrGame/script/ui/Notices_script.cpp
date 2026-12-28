// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"

#include "interface/GameUI.h"
#include "xrScriptEngine/ScriptExporter.hpp"
#include "xrUICore/Static/UIShape.h"

namespace
{
// Shows the node answer_<name> of ui_custom_msgs.xml in place of the answer before it; false: there is no such node.
bool show_answer(pcstr name) { return CurrentGameUI() && CurrentGameUI()->ShowAnswer(name); }

// A colour of the interface by its name in ui_theme.xml.
u32 theme_color(pcstr name)
{
    u32 color = 0xFFFFFFFF;
    UITheme::Color(name, color);
    return color;
}
} // namespace

struct NoticesScriptExport
{
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

void NoticesScriptExport::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState, "ui_notices")
    [
        def("answer", &show_answer),
        def("color", &theme_color)
    ];
}
