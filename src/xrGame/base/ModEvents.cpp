// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "ModEvents.h"

#include <mutex>
#include <thread>

namespace ModEvents
{
namespace
{
constexpr size_t a_frame = 256;

constinit Event* s_events = nullptr;
lua_State* s_state = nullptr;
int s_dispatcher = LUA_NOREF;
std::thread::id s_thread;
bool s_failed = false;

std::mutex s_lock;
xr_vector<std::function<void()>> s_later;
bool s_dropped = false;
} // namespace

Event::Event(const pcstr name) : m_name(name), m_next(std::exchange(s_events, this)) {}

void Hands::Enter(lua_State* const state, const int dispatcher)
{
    s_state = state;
    s_dispatcher = dispatcher;
    s_thread = std::this_thread::get_id();
    s_failed = false;
    for (Event* event = s_events; event; event = event->m_next)
        event->m_heard = false;
    const std::scoped_lock lock(s_lock);
    s_later.clear();
}

bool Hands::Listen(const pcstr name)
{
    bool found = false;
    for (Event* event = s_events; event; event = event->m_next)
        if (!xr_strcmp(event->m_name, name))
            event->m_heard = found = true;
    return found;
}

void Hands::Names(const std::function<void(pcstr)>& each)
{
    for (const Event* event = s_events; event; event = event->m_next)
        each(event->m_name);
}

lua_State* Hands::Reach(const pcstr name)
{
    if (!s_state || s_dispatcher == LUA_NOREF || !GEnv.ScriptEngine || GEnv.ScriptEngine->lua() != s_state)
        return nullptr;
    if (std::this_thread::get_id() != s_thread)
    {
        Failed(name, "told on a thread that is not the game's");
        return nullptr;
    }
    lua_rawgeti(s_state, LUA_REGISTRYINDEX, s_dispatcher);
    return s_state;
}

void Hands::Failed(const pcstr name, const pcstr why)
{
    if (!std::exchange(s_failed, true))
        Msg("! [MODS] event %s: %s", name, why ? why : "failed without a word");
}

void Later(std::function<void()> tell)
{
    const std::scoped_lock lock(s_lock);
    if (s_later.size() < a_frame)
        s_later.emplace_back(std::move(tell));
    else if (!std::exchange(s_dropped, true))
        Msg("! [MODS] more than %zu events in one frame: the rest is not told", a_frame);
}

void Flush()
{
    xr_vector<std::function<void()>> now;
    {
        const std::scoped_lock lock(s_lock);
        now.swap(s_later);
    }
    for (const auto& tell : now)
        tell();
}
} // namespace ModEvents
