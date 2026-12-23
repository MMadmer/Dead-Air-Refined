// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include <typeinfo>

struct GCstr;
namespace luabind
{
struct wrap_base;
}

// A virtual function a script class may override, as the C++ wrapper of the class asks about it on every call. Most
// classes of the game's scripts leave such a function alone or override it with one line that hands the arguments on to
// the C++ class's own. Both end in the function the wrapper reaches by itself, without the way through the virtual
// machine: a look-up by name, a protected call and the conversion of the arguments, there and back.
//
// The answer is read from the virtual machine's tables each time: what a script has changed since in the object, in its
// class or in a class it hands the call on to is seen at once.
class ScriptMethod
{
    pcstr m_name;
    u32 m_arguments;
    bool m_returns;
    // The name as the virtual machine of that number keeps it.
    u32 m_machine{};
    const GCstr* m_key{};

public:
    // The arguments are counted without the object itself.
    constexpr ScriptMethod(pcstr name, u32 arguments, bool returns)
        : m_name(name), m_arguments(arguments), m_returns(returns)
    {
    }

    // Whether the call ends in the implementation of the object's own C++ class. True as well for an object whose script
    // half is gone. Asked on the thread of the virtual machine.
    bool ends_native(const luabind::wrap_base& object, const std::type_info& own_class);

    // A virtual machine was made, luabind is open in it and it has run no script yet.
    static void on_new_machine(lua_State* L);
};

// Leaves a wrapper's virtual function by the C++ class's own where a call through the scripts would end there.
#define LUA_WRAPPER_NATIVE_FIRST(v_func_name, arguments, returns, ...)      \
    static constinit ScriptMethod method{#v_func_name, arguments, returns}; \
    if (method.ends_native(*this, typeid(inherited)))                       \
        return self_type::inherited::v_func_name(__VA_ARGS__);
