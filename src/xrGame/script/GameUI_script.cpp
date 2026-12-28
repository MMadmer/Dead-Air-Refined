#include "pch_script.h"

#include "xrUICore/Static/UIStatic.h"

#include "interface/GameUI.h"
#include "xrInterface/Stage/UIDialogHolder.h"

void CGameUI::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<StaticDrawableWrapper>("SDrawStaticStruct")
            .def_readwrite("m_endTime", &StaticDrawableWrapper::m_endTime)
            .def("wnd", &StaticDrawableWrapper::wnd),

        class_<CGameUI, CDialogHolder>("CUIGameCustom")
            .def("AddDialogToRender", &CGameUI::AddDialogToRender)
            .def("RemoveDialogToRender", &CGameUI::RemoveDialogToRender)
            .def("AddCustomStatic", +[](CGameUI* self, pcstr id)
            {
                return self->AddCustomStatic(id, false);
            })
            .def("AddCustomStatic", +[](CGameUI* self, pcstr id, bool singleInstance)
            {
                return self->AddCustomStatic(id, singleInstance);
            })
            .def("AddCustomStatic", &CGameUI::AddCustomStatic)
            .def("RemoveCustomStatic", &CGameUI::RemoveCustomStatic)
            .def("HideActorMenu", &CGameUI::HideActorMenu)
             //Alundaio
            .def("ShowActorMenu", &CGameUI::ShowActorMenu)
            .def("UpdateActorMenu", &CGameUI::UpdateActorMenu)
            .def("CurrentItemAtCell", &CGameUI::CurrentItemAtCell)
            //-Alundaio
            .def("HidePdaMenu", &CGameUI::HidePdaMenu)
            .def("show_messages", &CGameUI::ShowMessagesWindow)
            .def("hide_messages", &CGameUI::HideMessagesWindow)
            .def("GetCustomStatic", &CGameUI::GetCustomStatic)
            .def("update_fake_indicators", &CGameUI::update_fake_indicators)
            .def("enable_fake_indicators", &CGameUI::enable_fake_indicators),

        def("get_hud", +[]() -> CGameUI* { return CurrentGameUI(); })
    ];
}
