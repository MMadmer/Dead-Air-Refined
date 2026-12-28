// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"

#include "xrInterface/Model/Lessons.h"
#include "xrScriptEngine/ScriptExporter.hpp"

namespace
{
// At the next calm moment; false: no table has it, or it is learnt.
bool show_lesson(pcstr id) { return ui::lessons().Show(id); }
void learn_lesson(pcstr id) { ui::lessons().Learn(id); }
bool is_lesson_learnt(pcstr id) { return ui::lessons().Learnt(id); }
} // namespace

struct LessonsScriptExport
{
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

void LessonsScriptExport::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState, "ui_lessons")
    [
        def("show", &show_lesson),
        def("learn", &learn_lesson),
        def("is_learnt", &is_lesson_learnt)
    ];
}
