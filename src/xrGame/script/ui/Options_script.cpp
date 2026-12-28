// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"

#include "xrEngine/XR_IOConsole.h"
#include "xrEngine/xr_input.h"
#include "xrEngine/xr_level_controller.h"
#include "xrInterface/Model/Options.h"
#include "xrInterface/Views/Menu/UIEditKeyBind.h"
#include "xrInterface/Views/Menu/UIOptionRow.h"
#include "xrInterface/Views/Menu/UIOptionsView.h"
#include "xrScriptEngine/ScriptExporter.hpp"
#include "xrServices/ModUpdateService.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/Windows/UIWindow.h"

namespace
{
// { { name = <name>, title = <string id> }, ... }
luabind::object option_palettes(lua_State* L)
{
    luabind::object list = luabind::newtable(L);
    int index = 1;
    for (const UITheme::SPalette& palette : UITheme::Palettes())
    {
        luabind::object entry = luabind::newtable(L);
        entry["name"] = palette.name.c_str();
        entry["title"] = palette.title.c_str();
        list[index++] = entry;
    }
    return list;
}

pcstr option_palette()
{
    const shared_str name = UITheme::Palette();
    return name.size() ? name.c_str() : "";
}

// The marks of the maps of the game that is on; nil without one.
luabind::object option_marks(lua_State* L)
{
    ui::Options& options = ui::options();
    options.Refresh();
    if (!options.playing.Get())
        return luabind::object();
    luabind::object marks = luabind::newtable(L);
    marks["caches"] = options.marks->caches;
    marks["people"] = options.marks->people;
    marks["side_tasks"] = options.marks->side_tasks;
    marks["places"] = options.marks->places;
    return marks;
}

void set_option_marks(bool caches, bool people, bool side_tasks, bool places)
{
    ui::options().show_marks({ caches, people, side_tasks, places });
}

// The button of a gamepad an action has, 0: none.
int option_pad_button(pcstr action)
{
    const game_action* known = ActionNameToPtr(action, true);
    return known ? GetActionDik(known->id, 2) : 0;
}

// What the gamepad has: gyro, triggers (that resist the finger), light.
bool option_pad_has(pcstr part)
{
    if (0 == xr_strcmp(part, "gyro"))
        return pInput->GamepadHas(GamepadPart::Gyro);
    return pInput->GamepadHas(0 == xr_strcmp(part, "light") ? GamepadPart::Light : GamepadPart::Triggers);
}

// Another copy of the game waits for this one to end.
bool restart_the_game()
{
    if (!ModUpdateService::RestartGame())
        return false;
    Console->Execute("quit");
    return true;
}
} // namespace

struct OptionsScriptExport
{
    DECLARE_SCRIPT_REGISTER_FUNCTION(CUIStatic);
};

void OptionsScriptExport::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CUIOptionsView, CUIWindow>("CUIOptionsView")
            .def("Look", &CUIOptionsView::Look)
            .def("Set", &CUIOptionsView::Set),

        class_<CUIOptionRow, CUIStatic>("CUIOptionRow")
            .def("Caption", &CUIOptionRow::Caption)
            .def("SetClosed", &CUIOptionRow::SetClosed)
    ];

    module(luaState, "interface_settings")
    [
        def("palettes", &option_palettes),
        def("palette", &option_palette),
        def("map_marks", &option_marks),
        def("set_map_marks", &set_option_marks),
        def("pad_button", &option_pad_button),
        def("pad_has", &option_pad_has),
        def("restart_game", &restart_the_game),
        // whether the cell of a key (InitKeyBind, InitPadBind) waits for one: all keys are its
        def("key_waits", +[](CUIWindow* cell)
        {
            const auto* bind = smart_cast<const CUIEditKeyBind*>(cell);
            return bind && bind->Waits();
        })
    ];
}
