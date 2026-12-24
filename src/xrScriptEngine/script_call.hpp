// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "script_method.hpp"
#include "script_space.hpp"

#include <luabind/detail/push_to_lua.hpp>
#include <luabind/wrapper_base.hpp>

// A protected call into the scripts under way. Whichever way it is left, the stack of the virtual machine is as it was.
class ScriptCall
{
    lua_State* m_state;
    int m_top;
    int m_handler;

public:
    explicit ScriptCall(lua_State* L);
    ~ScriptCall() { lua_settop(m_state, m_top); }
    ScriptCall(const ScriptCall&) = delete;
    ScriptCall& operator=(const ScriptCall&) = delete;

    // The arguments of an object's function are counted with the object. Throws luabind::error, the handler has told
    // of it by then.
    void run(int arguments, int results) const;
};

// Calls a function that a script class may override: the object's own, else its class's, else the C++ class's.
template <ScriptMethodName Name, typename Result = void, typename... Args>
Result call_script_method(const luabind::wrap_base& object, Args&&... args)
{
    using namespace luabind::detail;
    constexpr bool returns = !std::is_void_v<Result>;
    const ScriptMethod& method = script_method<Name, u32(sizeof...(Args)), returns>;
    lua_State* L = wrap_access::ref(object).state();
    const ScriptCall call(L);
    method.push(object);
    (specialized_converter_policy_n<1, luabind::no_policies, typename unwrapped<Args>::type, cpp_to_lua>().to_lua(
         L, unwrapped<Args>::get(std::forward<Args>(args))),
        ...);
    call.run(int(sizeof...(Args)) + 1, returns);
    if constexpr (returns)
    {
        // The match prepares the converter; a value of another type is converted as far as it goes.
        specialized_converter_policy_n<0, luabind::no_policies, Result, lua_to_cpp> converter;
        converter.match(L, luabind::decorate_type_t<Result>(), -1);
        return converter.to_cpp(L, luabind::decorate_type_t<Result>(), -1);
    }
}
