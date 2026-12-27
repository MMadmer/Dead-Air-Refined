////////////////////////////////////////////////////////////////////////////
//	Module 		: script_engine.h
//	Created 	: 01.04.2004
//  Modified 	: 01.04.2004
//	Author		: Dmitriy Iassenev
//	Description : XRay Script Engine
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "xrCommon/xr_hash_map.h"
#include <string>
#include <string_view>


#include "xrCommon/xr_flat_map.h"
#include "xrCore/Threading/Lock.hpp"

#include "xrScriptEngine.hpp"
#include "ScriptExporter.hpp"
#include "script_space_forward.hpp"
#include "Functor.hpp"

class CScriptFunctionHandle;
class CScriptProcess;
class CScriptProfiler;
class CScriptThread;

enum class ScriptProcessor : u32
{
    Level = 0,
    Game = 1,
    Dummy = u32(-1),
};

enum class LuaMessageType : u32
{
    Info = 0,
    Error = 1,
    Message = 2,
    HookCall = 3,
    HookReturn = 4,
    HookLine = 5,
    HookCount = 6,
    HookTailReturn = u32(-1),
};

extern Flags32 g_LuaDebug;
extern int g_LuaDumpDepth;

class CScriptEngine
{
    friend class CScriptFunctionHandle;

public:
    constexpr static cpcstr ARGUMENT_ENGINE_NOJIT = "-nojit";
    using CScriptProcessStorage = xr_flat_map<ScriptProcessor, CScriptProcess*>;
    static const char* const GlobalNamespace;

private:
    lua_State* m_virtual_machine;
    CScriptThread* m_current_thread;
    bool m_reload_modules;
    // The names the global table was asked for that name no script file: every miss used to search the file system
    // again, and a script that checks a few optional globals a frame missed one after another.
    xr_flat_hash_set<xr_string, xr_string_hash, std::equal_to<>> m_no_files;
    // The file system's files_added() the set was made at: a script file that appears later is found.
    u32 m_no_files_stamp = 0;
    static string4096 g_ca_stdout;
    bool logReenterability = false;
    bool bindingsDumped = false;
    char* scriptBuffer = nullptr;
    size_t scriptBufferSize = 0;
    // pace_garbage_collector: the pause it set last (0 none yet), and whether a script took the pause over.
    int m_gc_pace_set = 0;
    bool m_gc_pace_off = false;
    // The functions the engine keeps by name (script_function.hpp): their references go before the machine closes.
    CScriptFunctionHandle* m_functions = nullptr;

protected:
    CScriptProcessStorage m_script_processes;
    int m_stack_level;

private:
    bool no_file_exists(pcstr file_name, size_t string_length);
    void add_no_file(pcstr file_name, size_t string_length);
    void forget_functions();
    // The engine a machine belongs to: the renderer runs its shader scripts in one of its own.
    static CScriptEngine& engine_of(lua_State* L);
    // Leaves a member of a namespace on the stack if there is one of that type.
    bool push_member(pcstr namespace_name, pcstr identifier, int type);

protected:
    bool parse_namespace(pcstr caNamespaceName, pstr b, size_t b_size, pstr c, size_t c_size);
    bool do_file(LPCSTR caScriptName, LPCSTR caNameSpaceName);
    void reinit();

    static constexpr std::pair<cpcstr, cpcstr> get_message_headers(LuaMessageType message)
    {
        switch (message)
        {
        case LuaMessageType::Info:
            return { "* [LUA] ", "[INFO]        " };

        case LuaMessageType::Error:
            return { "! [LUA] ", "[ERROR]       " };

        case LuaMessageType::Message:
            return { "[LUA] ", "[MESSAGE]     " };

        case LuaMessageType::HookCall:
            return { "[LUA][HOOK_CALL] ", "[CALL]        " };

        case LuaMessageType::HookReturn:
            return { "[LUA][HOOK_RETURN] ", "[RETURN]      " };

        case LuaMessageType::HookLine:
            return { "[LUA][HOOK_LINE] ", "[LINE]        " };

        case LuaMessageType::HookCount:
            return { "[LUA][HOOK_COUNT] ", "[COUNT]       " };

        case LuaMessageType::HookTailReturn:
            return { "[LUA][HOOK_TAIL_RETURN] ", "[TAIL_RETURN] " };

        default:
            NODEFAULT;
        }
    }

public:
    CScriptProfiler* m_profiler;

    lua_State* lua() { return m_virtual_machine; }
    void current_thread(CScriptThread* thread)
    {
        VERIFY(thread && !m_current_thread || !thread);
        m_current_thread = thread;
    }
    CScriptThread* current_thread() const { return m_current_thread; }
    bool load_buffer(
        lua_State* L, LPCSTR caBuffer, size_t tSize, LPCSTR caScriptName, LPCSTR caNameSpaceName = nullptr);
    bool load_file_into_namespace(LPCSTR caScriptName, LPCSTR caNamespaceName);
    bool namespace_loaded(LPCSTR caName, bool remove_from_stack = true);
    // Whether a namespace has a member of that type.
    bool object(pcstr namespace_name, pcstr identifier, int type);
    luabind::object name_space(LPCSTR namespace_name);

    template<typename... Args>
    int error_log(cpcstr format, Args... args)
    {
        string4096 log; // a longer text is cut
        const int result = std::snprintf(log, sizeof(log), format, args...);
        constexpr cpcstr header = "! [LUA][ERROR] ";
        Log(header, log);
        return result;
    }

    template<typename... Args>
    int script_log(LuaMessageType message, cpcstr format, Args... args)
    {
        int result = 0;

        if (message == LuaMessageType::Error || message == LuaMessageType::Message || g_LuaDebug.test(1))
        {
            string4096 log; // a longer text is cut
            if constexpr (sizeof...(Args) > 0)
                result = std::snprintf(log, sizeof(log), format, args...);
            else
                result = std::snprintf(log, sizeof(log), "%s", format);

            auto [logHeader, luaLogHeader] = get_message_headers(message);
            Log(logHeader, log);
        }

        if (message == LuaMessageType::Error && !logReenterability)
        {
            logReenterability = true;
            print_stack();
            logReenterability = false;
        }

        return result;
    }

    static bool print_output(lua_State* L, pcstr caScriptName, int iErrorCode = 0, pcstr caErrorText = nullptr);

private:
    static void print_error(lua_State* L, int iErrorCode);

public:
    static void on_error(lua_State* state);

    void print_stack(lua_State* L = nullptr);

    // Logs current value on the Lua stack
    // Expands the tables/userdata and logs their contents too
    void log_value(lua_State* L, pcstr name, int depth);

    using export_func = xray::script_export::export_func;

    CScriptEngine();
    virtual ~CScriptEngine();
    void init(export_func exporterFunc, bool loadGlobalNamespace);
    // XMS: fires at the end of init(), when the base Lua libraries and the
    // global namespace are ready. Set by xrGame during export registration.
    static void (*g_xms_on_init)(lua_State* L);
    virtual void unload();
    static int lua_panic(lua_State* L);
    static int lua_pcall_failed(lua_State* L);
    static void lua_hook_call(lua_State* L, lua_Debug* dbg);
    void setup_callbacks();
    bool load_file(const char* scriptName, const char* namespaceName);
    CScriptProcess* script_process(const ScriptProcessor& process_id) const;
    void add_script_process(const ScriptProcessor& process_id, CScriptProcess* script_process);
    void remove_script_process(const ScriptProcessor& process_id);
    static int auto_load(lua_State* L);
    void setup_auto_load();
    bool process_file_if_exists(LPCSTR file_name, bool warn_if_not_exist);
    bool process_file(LPCSTR file_name);
    bool process_file(LPCSTR file_name, bool reload_modules);
    bool function_object(LPCSTR function_to_call, luabind::object& object, int type = LUA_TFUNCTION);
    void parse_script_namespace(pcstr name, pstr ns, size_t nsSize, pstr func, size_t funcSize);
    template <typename TResult>
    IC bool functor(LPCSTR function_to_call, luabind::functor<TResult>& lua_function);
    void collect_all_garbage();
    // At the end of a frame: the collector's pause for its next cycle, by the heap and the low arena, and its work in the
    // microseconds the frame has to spare. Returns those it took.
    u32 pace_garbage_collector(u32 spare);

    CScriptProcess* CreateScriptProcess(shared_str name, shared_str scripts);
    CScriptThread* CreateScriptThread(LPCSTR caNamespaceName, bool do_string = false, bool reload = false);

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

template <typename TResult>
IC bool CScriptEngine::functor(LPCSTR function_to_call, luabind::functor<TResult>& lua_function)
{
    luabind::object object;
    if (!function_object(function_to_call, object))
        return false;
    lua_function = object;
    return true;
}
