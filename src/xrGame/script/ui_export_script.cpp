#include "pch_script.h"

#include "interface/MainMenu.h"
#include "xrServices/ModOptOut.h"

#include "xrUICore/ComboBox/UIComboBox.h"

// Including CScriptXmlInit to prevent it being optimized out by the linker

#include "xrInterface/Views/Talk/UIMessageBoxEx.h"
#include "xrInterface/Views/Menu/UIMMShniaga.h"
#include "xrInterface/Views/Menu/UISaveRow.h"
#include "xrInterface/Views/Menu/UISaveShot.h"
#include "xrInterface/Views/Talk/UISleepStatic.h"
#include "xrInterface/Stage/UIDialogWnd.h"
#include "xrInterface/Stage/UIDialogHolder.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/Windows/UIWindow.h"

void CDialogHolder::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CDialogHolder>("CDialogHolder")
            .def("TopInputReceiver", &CDialogHolder::TopInputReceiver)
            .def("MainInputReceiver", &CDialogHolder::TopInputReceiver)
            .def("SetTopInputReceiver", &CDialogHolder::SetMainInputReceiver)
            .def("SetMainInputReceiver", &CDialogHolder::SetMainInputReceiver)
            .def("start_stop_menu", &CDialogHolder::StartStopMenu)
            .def("AddDialogToRender", &CDialogHolder::AddDialogToRender)
            .def("RemoveDialogToRender", &CDialogHolder::RemoveDialogToRender)
    ];
}

void CUIDialogWnd::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CUIDialogWnd, CUIWindow>("CUIDialogWnd")
            .def("ShowDialog", &CUIDialogWnd::ShowDialog)
            .def("HideDialog", &CUIDialogWnd::HideDialog)
            .def("GetHolder", &CUIDialogWnd::GetHolder)
            .def("SetHolder", &CUIDialogWnd::SetHolder),

        class_<CUIMessageBoxEx, CUIDialogWnd>("CUIMessageBoxEx")
            .def(constructor<>())
            .def("Init", &CUIMessageBoxEx::InitMessageBox)
            .def("InitMessageBox", &CUIMessageBoxEx::InitMessageBox)
            .def("SetText", &CUIMessageBoxEx::SetText)
            .def("GetHost", &CUIMessageBoxEx::GetHost)
            .def("GetPassword", &CUIMessageBoxEx::GetPassword)
    ];
}

void CMainMenu::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CGameFont>("CGameFont")
            .enum_("EAligment")
            [
                value("alLeft", int(CGameFont::alLeft)),
                value("alRight", int(CGameFont::alRight)),
                value("alCenter", int(CGameFont::alCenter))
            ],

        class_<CMainMenu, CDialogHolder>("CMainMenu"),

        class_<CUIMMShniaga, CUIWindow>("CUIMMShniaga")
            .enum_("enum_page_id")
            [
                value("epi_main", CUIMMShniaga::epi_main),
                value("epi_new_game", CUIMMShniaga::epi_new_game),
                value("epi_new_network_game", CUIMMShniaga::epi_new_network_game)
            ]
            .def("SetVisibleMagnifier", &CUIMMShniaga::SetVisibleMagnifier)
            .def("SetPage", &CUIMMShniaga::SetPage)
            .def("ShowPage", &CUIMMShniaga::ShowPage)
            // By the name of a btn of the layout: false dims the line, and it is passed by.
            .def("EnableLine", &CUIMMShniaga::EnableLine),

        class_<CUISaveShot, CUIWindow>("CUISaveShot")
            .def("SetSave", &CUISaveShot::SetSave)
            .def("SetFrame", &CUISaveShot::SetFrame),

        class_<CUISaveRow, CUIWindow>("CUISaveRow")
            .def("SetSave", &CUISaveRow::SetSave)
            .def("SetMarked", &CUISaveRow::SetMarked)
            .def("Damaged", &CUISaveRow::Damaged)
    ];

    module(luaState, "main_menu")
    [
        def("get_main_menu", &MainMenu),
        // A mod declares itself by name; the engine then skips the update check, drops
        // the bug report entry and shows the names at the bottom of the menu. Available
        // from menu scripts too, i.e. before a level exists.
        def("disable_auto_update", +[](pcstr modName) { ModOptOut::DisableAutoUpdate(modName); }),
        def("auto_update_disabled", +[]() { return ModOptOut::AutoUpdateDisabled(); })
    ];
}

void CUISleepStatic::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CUISleepStatic, CUIStatic>("CUISleepStatic")
            .def(constructor<>())
    ];
}
