// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "script_engine.hpp"

// A function of the scripts that the engine calls by name time and again: "<namespace>.<function>". The name is worked
// out once, a look at the function is two reads of tables, so one that is loaded or assigned later takes effect at
// the next call. Lives as long as the program; the game thread's.
class CScriptFunctionHandle
{
    friend class CScriptEngine;

    cpcstr m_name;
    luabind::object& m_function;
    CScriptEngine* m_engine{}; // that knows of the handle and of its references
    CScriptFunctionHandle* m_next{};
    int m_space_key{};
    int m_function_key{};
    // The state of the files that the namespace was not found in.
    bool m_no_file{};
    u32 m_no_file_stamp{};

    void attach(CScriptEngine& engine);
    void detach();
    // Puts the namespace's table on the stack.
    bool push_space();
    bool load_space();

protected:
    CScriptFunctionHandle(cpcstr name, luabind::object& function) : m_name(name), m_function(function) {}
    ~CScriptFunctionHandle();
    CScriptFunctionHandle(const CScriptFunctionHandle&) = delete;
    CScriptFunctionHandle& operator=(const CScriptFunctionHandle&) = delete;

public:
    // Whether the scripts have the function now: it is the one the next call calls.
    bool find();
};

template <typename TResult>
class CScriptFunction : public CScriptFunctionHandle
{
    luabind::functor<TResult> m_functor;

public:
    explicit CScriptFunction(cpcstr name) : CScriptFunctionHandle(name, m_functor) {}
    // The functor goes before the handle.
    ~CScriptFunction() = default;

    template <typename... Args>
    TResult operator()(Args&&... args) const
    {
        return m_functor(std::forward<Args>(args)...);
    }
};
