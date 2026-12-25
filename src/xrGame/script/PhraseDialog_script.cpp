// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"
#include "object/dialog_definitions.h"
#include "alife/PhraseScript.h"

void CDialogScriptHelper::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CPhrase>("CPhrase")
            .def("GetPhraseScript", +[](CPhrase* self) { return &self->script; }),

        class_<DialogDefinition>("CPhraseDialog")
            .def("AddPhrase", &DialogDefinition::AddPhrase),

        class_<CDialogScriptHelper>("CPhraseScript")
            .def("AddPrecondition", &CDialogScriptHelper::AddPrecondition)
            .def("AddAction", &CDialogScriptHelper::AddAction)
            .def("AddHasInfo", &CDialogScriptHelper::AddHasInfo)
            .def("AddDontHasInfo", &CDialogScriptHelper::AddDontHasInfo)
            .def("AddGiveInfo", &CDialogScriptHelper::AddGiveInfo)
            .def("AddDisableInfo", &CDialogScriptHelper::AddDisableInfo)
            .def("SetScriptText", &CDialogScriptHelper::SetScriptText)
    ];
}
