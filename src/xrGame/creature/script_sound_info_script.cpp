#include "pch_script.h"

#include "creature/script_sound_info.h"
#include "object/script_game_object.h"

void CScriptSoundInfo::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CScriptSoundInfo>("SoundInfo")
            .def_readwrite("who", &CScriptSoundInfo::who)
            .def_readwrite("danger", &CScriptSoundInfo::dangerous)
            .def_readwrite("position", &CScriptSoundInfo::position)
            .def_readwrite("power", &CScriptSoundInfo::power)
            .def_readwrite("time", &CScriptSoundInfo::time)
    ];
}
