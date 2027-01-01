#include "stdafx.h"

#include "XR_IOConsole.h"
#include "IGame_Level.h"
#include "IGame_Persistent.h"
#include "Render.h"
#include "xr_ioc_cmd.h"

#include "xrScriptEngine/script_space.hpp"
#include "xrSound/Sound.h"
#include "xrXms/xms_catalog.h"

namespace
{
// The volumes of the player's that scripts turn down and give back by their commands.
struct TurnedVolume
{
    pcstr name;
    const float* players;
    HeldVolume* held;
};

const TurnedVolume* turned_volume(pcstr name)
{
    static constexpr TurnedVolume VOLUMES[] = {
        { "snd_volume_eff", &psSoundVEffects, &psSoundHeldEffects },
        { "snd_volume_music", &psSoundVMusic, &psSoundHeldMusic },
    };
    for (const TurnedVolume& volume : VOLUMES)
        if (name && !xr_stricmp(volume.name, name))
            return &volume;
    return nullptr;
}

// In the menu a script speaks for the player: what it sets there is the player's number.
bool menu_is_open()
{
    return !g_pGameLevel || (g_pGamePersistent && g_pGamePersistent->m_pMainMenu && g_pGamePersistent->m_pMainMenu->IsActive());
}

// Whether the command was a script's way to turn a volume down or to give it back: then the variable stays as it is.
bool turn_volume(pcstr command, VolumeHold HeldVolume::*holder)
{
    string64 name;
    float number = 0.f;
    if (!command || scan(command, name, number) != 2)
        return false;
    const TurnedVolume* volume = turned_volume(name);
    if (!volume)
        return false;

    VolumeHold& hold = volume->held->*holder;
    if (menu_is_open() && !hold.told(number))
    {
        hold.release();
        return false;
    }
    hold.turn(*volume->players, number);
    return true;
}
} // namespace

void CConsole::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        def("get_console", +[]()
        {
            return Console;
        }),

        class_<CConsole>("CConsole")
            .def("execute", +[](CConsole* self, pcstr command)
            {
                // a script's command is a script's even inside one the player typed (run_string);
                // the console checks it in protected mode (MOD_CATALOG 9.2)
                XMS::Protect::OriginScope scope(XMS::Protect::Origin::Script);
                if (!turn_volume(command, &HeldVolume::scripts))
                    self->Execute(command);
            })
            // The same of a scene's blackout, which lasts whatever other scripts do with the volume meanwhile.
            .def("execute_in_scene", +[](CConsole* self, pcstr command)
            {
                XMS::Protect::OriginScope scope(XMS::Protect::Origin::Script);
                if (!turn_volume(command, &HeldVolume::scene))
                    self->Execute(command);
            })
            .def("execute_script", +[](CConsole* self, pcstr script)
            {
                // every line of the file is checked in turn: it runs under the script's origin
                XMS::Protect::OriginScope scope(XMS::Protect::Origin::Script);
                self->ExecuteScript(script);
            })
            .def("show", &CConsole::Show)
            .def("hide", &CConsole::Hide)

            .def("get_string", &CConsole::GetString)
            .def("get_integer", +[](const CConsole* self, pcstr cmd)
            {
                int min = 0, max = 0;
                const int val = self->GetInteger(cmd, min, max);
                return val;
            })
            .def("get_bool", +[](const CConsole* self, pcstr cmd)
            {
                return self->GetBool(cmd);
            })
            .def("get_float", +[](const CConsole* self, pcstr cmd)
            {
                if (const TurnedVolume* volume = turned_volume(cmd))
                    return volume->held->scripts.tell(*volume->players);
                float min = 0.0f, max = 0.0f;
                const float val = self->GetFloat(cmd, min, max);
                return val;
            })
            // the player's own number of a volume, whatever is left of it
            .def("get_float_in_scene", +[](const CConsole* self, pcstr cmd)
            {
                if (const TurnedVolume* volume = turned_volume(cmd))
                {
                    volume->held->scene.tell(*volume->players);
                    return *volume->players;
                }
                float min = 0.0f, max = 0.0f;
                const float val = self->GetFloat(cmd, min, max);
                return val;
            })
            .def("get_token", &CConsole::GetToken)
            // the value before the player's settings were read; nil: the command has none
            .def("get_default", &CConsole::GetDefault)
            .def("execute_deferred", +[](CConsole*, pcstr string_to_execute)
            {
                Engine.Event.Defer("KERNEL:console", size_t(xr_strdup(string_to_execute)));
            }),

        // The values of a command that is a choice, in its order: { id, name }.
        def("console_tokens", +[](lua_State* L, pcstr command)
        {
            luabind::object tokens = luabind::newtable(L);
            int index = 1;
            for (const xr_token* token = command ? Console->GetXRToken(command) : nullptr; token && token->name; ++token)
            {
                luabind::object entry = luabind::newtable(L);
                entry["id"] = token->id;
                entry["name"] = token->name;
                tokens[index++] = entry;
            }
            return tokens;
        }),

        // The renderer is not chosen in the options any more: older option scripts keep their renderer row disabled.
        def("renderer_allow_override", +[]()
        {
            return false;
        }),

        def("level_texture_unload_supported", +[]()
        {
            return GEnv.Render != nullptr;
        })
    ];
}
