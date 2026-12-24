// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include <algorithm>
#include <typeinfo>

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
//
// There is more than one virtual machine (the game's, the renderer's), and what is known of one belongs to it: an object
// is asked about in the machine it lives in.
class ScriptMethod
{
    pcstr m_name;
    u32 m_arguments;
    bool m_returns;
    u32 m_index; // among all the methods
    ScriptMethod* m_next;

public:
    // The arguments are counted without the object itself.
    ScriptMethod(pcstr name, u32 arguments, bool returns);
    ScriptMethod(const ScriptMethod&) = delete;
    ScriptMethod& operator=(const ScriptMethod&) = delete;

    // Whether the call ends in the implementation of the object's own C++ class. True as well for an object whose script
    // half is gone. Asked on the thread of the virtual machine.
    bool ends_native(const luabind::wrap_base& object, const std::type_info& own_class) const;

    // The same, asked on any thread while the virtual machine rests. A class nobody has asked about yet cannot be
    // looked at there and answers false.
    bool known_native(const luabind::wrap_base& object, const std::type_info& own_class) const;

    // Puts what the call through the scripts calls on the stack of the object's virtual machine, and the object as its
    // first argument. Throws luabind::unresolved_name when there is nothing to call.
    void push(const luabind::wrap_base& object) const;

    // A virtual machine was made, luabind is open in it and it has run no script yet.
    static void on_new_machine(lua_State* L);
};

template <size_t Size>
struct ScriptMethodName
{
    char text[Size];

    consteval ScriptMethodName(const char (&name)[Size]) { std::ranges::copy(name, text); }
};

// The function of that name and shape, one for all the classes that have it.
template <ScriptMethodName Name, u32 Arguments, bool Returns>
inline ScriptMethod script_method{Name.text, Arguments, Returns};

// Leaves a wrapper's virtual function by the C++ class's own where a call through the scripts would end there.
#define LUA_WRAPPER_NATIVE_FIRST(v_func_name, arguments, returns, ...)                             \
    if (script_method<#v_func_name, arguments, returns>.ends_native(*this, typeid(inherited)))     \
        return self_type::inherited::v_func_name(__VA_ARGS__);
