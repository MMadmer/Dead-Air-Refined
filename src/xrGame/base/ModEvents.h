// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What happens in the game, told to the scripts of mods: xms.events of a module and RegisterScriptCallback of a classic mod hear
// the same names (docs/dead-air/MODDING.md, "Events"). The one who knows of it has an Event and tells it:
//
//     const ModEvents::Event s_thrown{"grenade_thrown"};
//     s_thrown.tell(grenade->lua_game_object(), thrower->lua_game_object());
//
// Costs the read of a flag while nobody listens. The game's thread alone tells; who is on another one, or within the step of the
// physics, leaves it to Later and takes ids along, not objects.
#pragma once

#include "xrScriptEngine/script_engine.hpp"

#include <functional>
#include <utility>

namespace ModEvents
{
class Event
{
public:
    // `name` is a literal; the event lives as long as the program.
    explicit Event(pcstr name);
    Event(const Event&) = delete;
    Event& operator=(const Event&) = delete;

    [[nodiscard]] bool heard() const { return m_heard; }
    template <typename... Args>
    void tell(Args... args) const;
    // False: somebody refused, and it does not happen. What a handler may change is given to it as an object of its own.
    template <typename... Args>
    [[nodiscard]] bool ask(Args... args) const;

private:
    friend class Hands;
    pcstr m_name;
    Event* m_next;
    bool m_heard{};
};

// The way into Lua. Nobody but Event and the scripts' side of it (script/mod_events_script.cpp) needs it.
class Hands
{
public:
    // A new state of Lua: nobody listens. `dispatcher` is the reference of function(name, ...) -> bool in its registry.
    static void Enter(lua_State* state, int dispatcher);
    static bool Listen(pcstr name); // false: no such event
    static void Names(const std::function<void(pcstr)>& each);

    // The dispatcher on the top of the state's stack, null when it is not for this thread or this state.
    static lua_State* Reach(pcstr name);
    static void Failed(pcstr name, pcstr why);
};

// From any thread; told at the end of the frame. Past the limit of one frame the rest is dropped, and the log says so once.
void Later(std::function<void()> tell);
void Flush();

template <typename... Args>
bool Event::ask(Args... args) const
{
    if (!m_heard)
        return true;
    lua_State* const L = Hands::Reach(m_name);
    if (!L)
        return true;
    try
    {
        const luabind::object dispatcher(luabind::from_stack(L, -1));
        lua_pop(L, 1);
        // Moved, for Lua to have a copy of its own: of a value that has a name it would keep the address.
        return luabind::call_function<bool>(dispatcher, m_name, std::move(args)...);
    }
    catch (const std::exception& error)
    {
        Hands::Failed(m_name, error.what());
    }
    return true;
}

template <typename... Args>
void Event::tell(Args... args) const
{
    (void)ask(args...);
}
} // namespace ModEvents
