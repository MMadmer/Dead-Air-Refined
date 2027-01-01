////////////////////////////////////////////////////////////////////////////
//  Module      : script_engine.cpp
//  Created     : 01.04.2004
//  Modified    : 01.04.2004
//  Author      : Dmitriy Iassenev
//  Description : XRay Script Engine
////////////////////////////////////////////////////////////////////////////

#include "pch.hpp"

#include "Common/Noncopyable.hpp"

#include "script_engine.hpp"
#include "script_function.hpp"
#include "script_method.hpp"
#include "script_process.hpp"
#include "script_profiler.hpp"
#include "script_text.hpp"
#include "script_thread.hpp"
#include "BindingsDumper.hpp"

#include "Libraries/LuaLibraries.hpp"
#include "script_protect.hpp"
#include "xrCore/Hitches.h"
#include "xrCore/Tuning.h"
#include "xrCore/XML/ModScript.h"
#include "xrXms/xms_catalog.h"

#include <luabind/class_info.hpp>

#include <cstring>
#include <mutex>
#include <cstdarg>

Flags32 g_LuaDebug;
int g_LuaDumpDepth = 0;

#define SCRIPT_GLOBAL_NAMESPACE "_G"

static const char* file_header_old = "local function script_name() \
return \"%s\" \
end \
local this = {} \
%s this %s \
setmetatable(this, {__index = " SCRIPT_GLOBAL_NAMESPACE "}) \
setfenv(1, this) ";

static const char* file_header_new = "local function script_name() \
return \"%s\" \
end \
local this = {} \
this." SCRIPT_GLOBAL_NAMESPACE " = " SCRIPT_GLOBAL_NAMESPACE " \
%s this %s \
setfenv(1, this) ";

static const char* file_header = nullptr;

static void* __cdecl luabind_allocator(void*, const void* pointer, size_t const size)
{
    if (!size)
    {
        void* non_const_pointer = const_cast<void*>(pointer);
        xr_free(non_const_pointer);
        return nullptr;
    }
    if (!pointer)
    {
        return xr_malloc(size);
    }
    void* non_const_pointer = const_cast<void*>(pointer);
    return xr_realloc(non_const_pointer, size);
}

namespace
{
void LuaJITLogError(lua_State* ls, const char* msg)
{
    const char* info = nullptr;
    if (!lua_isnil(ls, -1))
    {
        info = lua_tostring(ls, -1);
        lua_pop(ls, 1);
    }
    Msg("! LuaJIT: %s (%s)", msg, info ? info : "no info");
}
// tries to execute 'jit'+command
bool RunJITCommand(lua_State* ls, const char* command)
{
    string128 buf;
    xr_strcpy(buf, "jit.");
    xr_strcat(buf, command);
    if (luaL_dostring(ls, buf))
    {
        LuaJITLogError(ls, "Unrecognized command");
        return false;
    }
    return true;
}

// The first places of a machine's registry, taken before anything else has one: luaL_ref counts on from them.
constexpr int place_of_engine = 1;
constexpr int place_of_error_handler = 2;

// Without LJ_GC64 all Lua memory comes from below 2 GB, out of an arena LuaJIT reserves when the
// process starts. The numbers tell scripts that used their memory up from a process that never
// got the address space: "not enough memory" reads the same in both cases.
void LogLuaLowMemory(bool failure)
{
    luaJIT_LowMem info;
    const int regions = luaJIT_lowmem(&info);
    if (!regions && !info.outside)
        return; // the system keeps the low addresses free by itself

    constexpr size_t megabyte = 1024 * 1024;
    // The scripts of a long session do not fit into less.
    constexpr size_t comfortable = 512 * megabyte;
    const bool alarming = failure || info.reserved < comfortable;

    Msg("%s LuaJIT low memory: %u MB reserved in %d region(s), %u MB in use, peak %u MB, %u MB outside the arena",
        alarming ? "!" : "*", u32(info.reserved / megabyte), regions, u32(info.used / megabyte),
        u32(info.peak / megabyte), u32(info.outside / megabyte));
}
}

const char* const CScriptEngine::GlobalNamespace = SCRIPT_GLOBAL_NAMESPACE;

string4096 CScriptEngine::g_ca_stdout;

void CScriptEngine::forget_functions()
{
    while (m_functions)
    {
        m_functions->m_function = luabind::object();
        m_functions->detach();
    }
}

CScriptEngine& CScriptEngine::engine_of(lua_State* L)
{
    lua_rawgeti(L, LUA_REGISTRYINDEX, place_of_engine);
    auto* const engine = static_cast<CScriptEngine*>(lua_touserdata(L, -1));
    lua_pop(L, 1);
    return *engine;
}

void CScriptEngine::reinit()
{
    if (m_virtual_machine)
    {
        if (m_profiler)
            m_profiler->OnDispose(m_virtual_machine);

        forget_functions();
        lua_close(m_virtual_machine);
    }
    m_gc_pace_set = 0;
    m_gc_pace_off = false;
    m_no_files.clear();
    // LuaJIT FR1 requires its low-address allocator inside a 64-bit process.
    m_virtual_machine = luaL_newstate();
    if (!m_virtual_machine)
    {
        Log("! ERROR : Cannot initialize script virtual machine!");
        LogLuaLowMemory(true);
        return;
    }
    lua_pushlightuserdata(m_virtual_machine, this);
    lua_rawseti(m_virtual_machine, LUA_REGISTRYINDEX, place_of_engine);
    lua_pushcfunction(m_virtual_machine, &CScriptEngine::lua_pcall_failed);
    lua_rawseti(m_virtual_machine, LUA_REGISTRYINDEX, place_of_error_handler);

    static std::once_flag lowMemoryReported;
    std::call_once(lowMemoryReported, [] { LogLuaLowMemory(false); });
    if (strstr(Core.Params, "-_g"))
        file_header = file_header_new;
    else
        file_header = file_header_old;
    if (!scriptBuffer)
    {
        scriptBufferSize = 1024 * 1024;
        scriptBuffer = xr_alloc<char>(scriptBufferSize);
    }

    if (m_profiler)
        m_profiler->OnReinit(m_virtual_machine);
}

void CScriptEngine::print_stack(lua_State* L)
{
    if (!L)
        L = lua();

    // this runs from the FAILURE handler; if the VM is gone (torn down, the fault came
    // before creation or from a foreign thread), lua_isstring(nullptr) crashed a second
    // time INSIDE the report of the first fault. Diagnostics must stay silent, not kill.
    if (!L)
    {
        Log("~ Script stack unavailable: the Lua VM is not created or already destroyed");
        return;
    }

    if (lua_isstring(L, -1))
    {
        pcstr err = lua_tostring(L, -1);
        script_log(LuaMessageType::Error, "%s", err);
    }

    lua_Debug l_tDebugInfo;
    for (int i = 0; lua_getstack(L, i, &l_tDebugInfo); i++)
    {
        lua_getinfo(L, "nSlu", &l_tDebugInfo);

        if (!xr_strcmp(l_tDebugInfo.what, "C"))
        {
            script_log(LuaMessageType::Error, "%2d : [C  ] %s", i, l_tDebugInfo.name ? l_tDebugInfo.name : "");
        }
        else
        {
            string_path temp;
            if (l_tDebugInfo.name)
                xr_sprintf(temp, "%s(%d)", l_tDebugInfo.name, l_tDebugInfo.linedefined);
            else
                xr_sprintf(temp, "function <%s:%d>", l_tDebugInfo.short_src, l_tDebugInfo.linedefined);

            script_log(LuaMessageType::Error, "%2d : [%3s] %s(%d) : %s", i, l_tDebugInfo.what,
                l_tDebugInfo.short_src, l_tDebugInfo.currentline, temp);
        }

        // Giperion: verbose log
        if (g_LuaDumpDepth > 0)
        {
            script_log(LuaMessageType::Error, "\t Locals: ");
            int VarID = 1;
            pcstr name;

            while ((name = lua_getlocal(L, &l_tDebugInfo, VarID++)) != nullptr)
            {
                luabind::detail::stack_pop pop{ L, 1 };
                log_value(L, name, 1);
            }
        }
        // -Giperion
    }
}

void CScriptEngine::log_value(lua_State* L, pcstr name, int depth)
{
    using namespace luabind::detail;

    string32 tab_buffer{};
    std::memset(tab_buffer, '\t', std::min(int(sizeof(tab_buffer) - 1), depth));

    string256 value{};
    char colon{ ':' };
    bool log_table{};

    const int ntype = lua_type(L, -1);
    pcstr type = lua_typename(L, ntype);

    switch (ntype)
    {
    case LUA_TNIL:
    case LUA_TFUNCTION:
    case LUA_TTHREAD:
        colon = '\0';
        break;

    case LUA_TNUMBER:
        xr_sprintf(value, "%f", lua_tonumber(L, -1));
        break;

    case LUA_TBOOLEAN:
        xr_sprintf(value, "%s", lua_toboolean(L, -1) ? "true" : "false");
        break;

    case LUA_TSTRING:
        xr_sprintf(value, "%.255s", lua_tostring(L, -1));
        break;

    case LUA_TTABLE:
        if (depth <= g_LuaDumpDepth)
            log_table = true;
        else
            xr_sprintf(value, "[...]");
        break;

    case LUA_TUSERDATA:
        if (const auto* object = get_instance(L, -1))
        {
            if (const auto* rep = object->crep())
            {
                type = rep->name();
                if (depth <= g_LuaDumpDepth)
                {
                    lua_getfenv(L, -1);
                    log_table = true;
                }
                else
                    xr_sprintf(value, "[...]");
                break;
            }
        }
        [[fallthrough]];

    default:
        xr_strcpy(value, "[not available]");
        break;
    }

    script_log(LuaMessageType::Error, "%s %s %s %c %s", tab_buffer, type, name, colon, value);
    if (log_table)
    {
        luabind::table members(luabind::from_stack(L, -1));
        for (luabind::iterator it(members), end; it != end; ++it)
        {
            auto proxy = *it;
            proxy.push(L);
            stack_pop pop{ L, 1 };
            if (lua_iscfunction(L, -1))
                continue;
            log_value(L, lua_tostring(L, -2), depth + 1);
        }

        if (ntype == LUA_TUSERDATA)
            lua_pop(L, 1);
    }
}

bool CScriptEngine::parse_namespace(pcstr caNamespaceName, pstr b, size_t b_size, pstr c, size_t c_size)
{
    *b = 0;
    *c = 0;
    xr_string names = caNamespaceName;
    pstr S = names.data();
    for (int i = 0;; i++)
    {
        if (!xr_strlen(S))
        {
            script_log(LuaMessageType::Error, "the namespace name %s is incorrect!", caNamespaceName);
            return false;
        }
        pstr S1 = strchr(S, '.');
        if (S1)
            *S1 = 0;
        if (i)
            xr_strcat(b, b_size, "{");
        xr_strcat(b, b_size, S);
        xr_strcat(b, b_size, "=");
        if (i)
            xr_strcat(c, c_size, "}");
        if (S1)
            S = ++S1;
        else
            break;
    }
    return true;
}

bool CScriptEngine::load_buffer(
lua_State* L, LPCSTR caBuffer, size_t tSize, LPCSTR caScriptName, LPCSTR caNameSpaceName)
{
    int l_iErrorCode;
    if (caNameSpaceName && xr_strcmp(GlobalNamespace, caNameSpaceName))
    {
        string512 insert, a, b;
        LPCSTR header = file_header;
        if (!parse_namespace(caNameSpaceName, a, sizeof(a), b, sizeof(b)))
            return false;
        xr_sprintf(insert, header, caNameSpaceName, a, b);
        const size_t str_len = xr_strlen(insert);
        const size_t total_size = str_len + tSize + 1;
        if (total_size >= scriptBufferSize)
        {
            scriptBufferSize = total_size;
            scriptBuffer = (char*)xr_realloc(scriptBuffer, scriptBufferSize);
        }
        xr_strcpy(scriptBuffer, total_size, insert);
        std::memcpy(scriptBuffer + str_len, caBuffer, tSize);
        l_iErrorCode = luaL_loadbuffer(L, scriptBuffer, tSize + str_len, caScriptName);
    }
    else
        l_iErrorCode = luaL_loadbuffer(L, caBuffer, tSize, caScriptName);
    if (l_iErrorCode)
    {
        print_output(L, caScriptName, l_iErrorCode);
        on_error(L);
        return false;
    }
    return true;
}

bool CScriptEngine::do_file(LPCSTR caScriptName, LPCSTR caNameSpaceName)
{
    const Hitches::Scope work(Hitches::Work::Script, caScriptName);
    int start = lua_gettop(lua());
    string_path l_caLuaFileName;
    bool gave_way = false;
    IReader* l_tpFileReader = ModScript::open(caScriptName, &gave_way);
    if (!l_tpFileReader)
    {
        script_log(LuaMessageType::Error, "Cannot open file \"%s\"", caScriptName);
        return false;
    }
    if (gave_way)
        Msg("* The script of a mod: %s", caScriptName);
    strconcat(sizeof(l_caLuaFileName), l_caLuaFileName, "@", caScriptName);
    if (!load_buffer(lua(), static_cast<LPCSTR>(l_tpFileReader->pointer()), l_tpFileReader->length(),
        l_caLuaFileName, caNameSpaceName))
    {
        lua_settop(lua(), start);
        FS.r_close(l_tpFileReader);
        return false;
    }
    if (caNameSpaceName)
        ScriptText::Loaded(caNameSpaceName,
            {static_cast<const char*>(l_tpFileReader->pointer()), size_t(l_tpFileReader->length())});
    FS.r_close(l_tpFileReader);
    const int l_iErrorCode = lua_pcall(lua(), 0, 0, 0);
    if (l_iErrorCode)
    {
        print_output(lua(), caScriptName, l_iErrorCode);
        on_error(lua());
        lua_settop(lua(), start);
        return false;
    }
    return true;
}

bool CScriptEngine::load_file_into_namespace(LPCSTR caScriptName, LPCSTR caNamespaceName)
{
    int start = lua_gettop(lua());
    if (!do_file(caScriptName, caNamespaceName))
    {
        lua_settop(lua(), start);
        return false;
    }
    VERIFY(lua_gettop(lua()) == start);
    return true;
}

bool CScriptEngine::namespace_loaded(LPCSTR name, bool remove_from_stack)
{
    [[maybe_unused]] int start = lua_gettop(lua());

    lua_pushstring(lua(), GlobalNamespace);
    lua_rawget(lua(), LUA_GLOBALSINDEX);
    string256 S2 = { 0 };
    xr_strcpy(S2, name);
    pstr S = S2;
    for (;;)
    {
        if (!xr_strlen(S))
        {
            VERIFY(lua_gettop(lua()) >= 1);
            lua_pop(lua(), 1);
            VERIFY(start == lua_gettop(lua()));
            return false;
        }
        pstr S1 = strchr(S, '.');
        if (S1)
            *S1 = 0;
        lua_pushstring(lua(), S);
        lua_rawget(lua(), -2);
        if (lua_isnil(lua(), -1))
        {
            VERIFY(lua_gettop(lua()) >= 2);
            lua_pop(lua(), 2);
            VERIFY(start == lua_gettop(lua()));
            return false; // there is no namespace!
        }
        else if (!lua_istable(lua(), -1))
        {
            VERIFY(lua_gettop(lua()) >= 1);
            lua_pop(lua(), 1);
            VERIFY(start == lua_gettop(lua()));
            FATAL(" Error : the namespace name is already being used by the non-table object!\n");
            return false;
        }
        lua_remove(lua(), -2);
        if (S1)
            S = ++S1;
        else
            break;
    }
    if (!remove_from_stack)
        VERIFY(lua_gettop(lua()) == start + 1);
    else
    {
        VERIFY(lua_gettop(lua()) >= 1);
        lua_pop(lua(), 1);
        VERIFY(lua_gettop(lua()) == start);
    }
    return true;
}

bool CScriptEngine::push_member(pcstr namespace_name, pcstr identifier, int type)
{
    if (!namespace_loaded(namespace_name, false))
        return false;
    lua_State* L = lua();
    lua_pushstring(L, identifier);
    lua_rawget(L, -2);
    lua_remove(L, -2);
    if (lua_type(L, -1) == type)
        return true;
    lua_pop(L, 1);
    return false;
}

bool CScriptEngine::object(pcstr namespace_name, pcstr identifier, int type)
{
    if (!push_member(namespace_name, identifier, type))
        return false;
    lua_pop(lua(), 1);
    return true;
}

luabind::object CScriptEngine::name_space(LPCSTR namespace_name)
{
    string256 S1 = { 0 };
    xr_strcpy(S1, namespace_name);
    pstr S = S1;
    luabind::object lua_namespace = luabind::globals(lua());
    for (;;)
    {
        if (!xr_strlen(S))
            return lua_namespace;
        pstr I = strchr(S, '.');
        if (!I)
            return lua_namespace[(const char*)S];
        *I = 0;
        lua_namespace = lua_namespace[(const char*)S];
        S = I + 1;
    }
}

bool CScriptEngine::print_output(lua_State* L, pcstr caScriptFileName, int errorCode, pcstr caErrorText)
{
    if (caErrorText)
    {
        const auto [logHeader, luaLogHeader] = get_message_headers(LuaMessageType::Error);
        Msg("%sSCRIPT ERROR: %s\n", logHeader, caErrorText);
    }

    if (errorCode)
        print_error(L, errorCode);

    if (!lua_isstring(L, -1))
        return false;

    const auto S = lua_tostring(L, -1);

    if (!xr_strcmp(S, "cannot resume dead coroutine"))
    {
        VERIFY2("Please do not return any values from main!!!", caScriptFileName);
    }
    else
    {
        if (!errorCode)
            engine_of(L).script_log(LuaMessageType::Info, "Output from %s", caScriptFileName);
    }

    return true;
}

void CScriptEngine::print_error(lua_State* L, int iErrorCode)
{
    CScriptEngine& engine = engine_of(L);
    switch (iErrorCode)
    {
    case LUA_ERRRUN:
        engine.script_log(LuaMessageType::Error, "SCRIPT RUNTIME ERROR");
        break;
    case LUA_ERRMEM:
        engine.script_log(LuaMessageType::Error, "SCRIPT ERROR (memory allocation)");
        LogLuaLowMemory(true);
        break;
    case LUA_ERRERR:
        engine.script_log(LuaMessageType::Error, "SCRIPT ERROR (while running the error handler function)");
        break;
    case LUA_ERRFILE:
        engine.script_log(LuaMessageType::Error, "SCRIPT ERROR (while running file)");
        break;
    case LUA_ERRSYNTAX:
        engine.script_log(LuaMessageType::Error, "SCRIPT SYNTAX ERROR");
        break;
    case LUA_YIELD:
        engine.script_log(LuaMessageType::Info, "Thread is yielded");
        break;
    default: engine.script_log(LuaMessageType::Error, "SCRIPT ERROR %d", iErrorCode);
    }
}

CScriptEngine::CScriptEngine()
{
    luabind::allocator = &luabind_allocator;
    luabind::allocator_context = nullptr;
    m_current_thread = nullptr;
    m_virtual_machine = nullptr;
    m_profiler = xr_new<CScriptProfiler>(this);
    m_stack_level = 0;
    m_reload_modules = false;
    m_no_files.clear();
}

CScriptEngine::~CScriptEngine()
{
    if (m_profiler)
    {
        if (m_virtual_machine)
            m_profiler->OnDispose(m_virtual_machine);

        xr_delete(m_profiler);
    }

    if (m_virtual_machine)
    {
        forget_functions();
        lua_close(m_virtual_machine);
    }
    while (!m_script_processes.empty())
        remove_script_process(m_script_processes.begin()->first);
    if (scriptBuffer)
        xr_free(scriptBuffer);
}

void CScriptEngine::unload()
{
    lua_settop(lua(), m_stack_level);
    m_no_files.clear();
}

int CScriptEngine::lua_panic(lua_State* L)
{
    print_output(L, "", LUA_ERRRUN, "PANIC");
    FATAL("Lua panic");
    return 0;
}

int CScriptEngine::lua_pcall_failed(lua_State* L)
{
    print_output(L, "", LUA_ERRRUN);
    on_error(L);

    if (xrDebug::WouldShowErrorMessage())
    {
        static bool ignoreAlways;
        xrDebug::Fail(ignoreAlways, DEBUG_INFO, "LUA error", lua_tostring(L, -1));
    }

    // One result, the message: it is what the protected call answers with.
    return 1;
}

void CScriptEngine::setup_callbacks()
{
    // One handler for the life of the machine: a closure made for every protected call would be half of the garbage
    // the scripts leave.
    luabind::set_pcall_callback([](lua_State* L) { lua_rawgeti(L, LUA_REGISTRYINDEX, place_of_error_handler); });
    lua_atpanic(lua(), CScriptEngine::lua_panic);
}

void CScriptEngine::lua_hook_call(lua_State* L, lua_Debug* dbg)
{
    if (CScriptProfiler* profiler = engine_of(L).m_profiler)
        profiler->OnLuaHookCall(L, dbg);
}

int CScriptEngine::auto_load(lua_State* L)
{
    if (lua_gettop(L) < 2 || !lua_istable(L, 1) || !lua_isstring(L, 2))
    {
        lua_pushnil(L);
        return 1;
    }
    engine_of(L).process_file_if_exists(lua_tostring(L, 2), false);
    lua_rawget(L, 1);
    return 1;
}

void CScriptEngine::setup_auto_load()
{
    luaL_newmetatable(lua(), "XRAY_AutoLoadMetaTable");
    lua_pushstring(lua(), "__index");
    lua_pushcfunction(lua(), CScriptEngine::auto_load);
    lua_settable(lua(), -3);
    lua_pushstring(lua(), GlobalNamespace);
    lua_gettable(lua(), LUA_GLOBALSINDEX);
    luaL_getmetatable(lua(), "XRAY_AutoLoadMetaTable");
    lua_setmetatable(lua(), -2);
    //. ??????????
    // lua_settop(lua(), 0);
}

// initialize lua standard library functions
struct luajit
{
    static void open_lib(lua_State* L, pcstr module_name, lua_CFunction function)
    {
        lua_pushcfunction(L, function);
        lua_pushstring(L, module_name);
        lua_call(L, 1, 0);
    }

    static void allow_escape_sequences(bool allowed)
    {
        lj_allow_escape_sequences(allowed ? 1 : 0);
    }
};

void CScriptEngine::init(export_func exporter, bool loadGlobalNamespace)
{
    reinit();
    // Nothing below works without a state; the null one used to crash inside luabind instead.
    R_ASSERT2(lua(), "Cannot create the Lua virtual machine: LuaJIT got no memory below 2 GB");
    luabind::open(lua());
    ScriptMethod::on_new_machine(lua());

    // Workarounds to preserve backwards compatibility with game scripts
    {
        const bool nilConversion =
            pSettingsGrizzly->read_if_exists<bool>("lua_scripting", "allow_nil_conversion", true);

        luabind::allow_nil_conversion(nilConversion);
        luabind::disable_super_deprecation();

        const bool escapeSequences =
            pSettingsGrizzly->read_if_exists<bool>("lua_scripting", "allow_escape_sequences", false);
        luajit::allow_escape_sequences(escapeSequences);
    }

    luabind::bind_class_info(lua());
    setup_callbacks();
    if (exporter)
        exporter(lua());
    if (std::strstr(Core.Params, "-dump_bindings") && !bindingsDumped)
    {
        bindingsDumped = true;
        static int dumpId = 1;
        string_path filePath;
        xr_sprintf(filePath, "ScriptBindings_%d.txt", dumpId++);
        FS.update_path(filePath, "$app_data_root$", filePath);
        IWriter* writer = FS.w_open(filePath);
        BindingsDumper dumper;
        BindingsDumper::Options options = {};
        options.ShiftWidth = 4;
        options.IgnoreDerived = true;
        options.StripThis = true;
        dumper.Dump(lua(), writer, options);
        FS.w_close(writer);
    }

    luajit::open_lib(lua(), "", luaopen_base);
    luajit::open_lib(lua(), LUA_LOADLIBNAME, luaopen_package);
    luajit::open_lib(lua(), LUA_TABLIBNAME, luaopen_table);
    luajit::open_lib(lua(), LUA_IOLIBNAME, luaopen_io);
    luajit::open_lib(lua(), LUA_OSLIBNAME, luaopen_os);
    luajit::open_lib(lua(), LUA_MATHLIBNAME, luaopen_math);
    luajit::open_lib(lua(), LUA_STRLIBNAME, luaopen_string);
    luajit::open_lib(lua(), LUA_BITLIBNAME, luaopen_bit);
    // ffi is native code by definition: a protected state never gets it (MOD_CATALOG 9.2;
    // ScriptProtect::Apply closes the way LuaJIT would open it by itself)
    const bool protectedMode = XMS::Catalog::ProtectedMode();
    if (!protectedMode)
        luajit::open_lib(lua(), LUA_FFILIBNAME, luaopen_ffi);
    luajit::open_lib(lua(), LUA_DBLIBNAME, luaopen_debug);

    open_script_libraries(lua());

    // Game scripts doesn't call randomize but use random
    // So, we should randomize in the engine.
    {
        pcstr randomSeed = "math.randomseed(os.time())";
        pcstr mathRandom = "math.random()";

        luaL_dostring(lua(), randomSeed);
        // It's a good practice to call random few times before using it
        for (int i = 0; i < 3; ++i)
            luaL_dostring(lua(), mathRandom);
    }

    // Adds gamedata folder as module root for lua `require` and allows usage of built-in lua module system.
    // Notes:
    // - Does not resolve files inside archived game files
    // Example:
    // `local example = require("scripts.folder.file")` tries to import `gamedata\scripts\folder\file.script`
    {
        string_path gamedataPath;
        string_path packagePath;

        FS.update_path(gamedataPath, "$game_data$", "?.script;");
        xr_sprintf(packagePath, "package.path = package.path .. [[%s]]", gamedataPath);

        luaL_dostring(lua(), packagePath);
     }

    // XXX nitrocaster: with vanilla scripts, '-nojit' option requires script profiler to be disabled. The reason
    // is that lua hooks somehow make 'super' global unavailable (is's used all over the vanilla scripts).
    // You can disable script profiler by commenting out the following lines in the beginning of _g.script:
    // if (jit == nil) then
    //     profiler.setup_hook()
    // end
    //
    // Update: '-nojit' option adds garbage to stack and luabind calls fail
    if (!strstr(Core.Params, ARGUMENT_ENGINE_NOJIT))
    {
        luajit::open_lib(lua(), LUA_JITLIBNAME, luaopen_jit);
        // A trace cache for a whole game's scripts: the default 1000 traces and 512 KB of machine code filled up at the
        // lamp hall every few seconds, LuaJIT flushed them all and recorded the same code again (585 traces in 5 s).
        // The optimization level stays 3; the limits change what is kept, never what a script computes.
        RunJITCommand(lua(), "opt.start('maxtrace=8000', 'maxmcode=16384', 'sizemcode=256')");
    }
    // every library is open and no script has run yet
    if (protectedMode)
        ScriptProtect::Apply(lua());
    setup_auto_load();

    if (loadGlobalNamespace)
    {
        bool save = m_reload_modules;
        m_reload_modules = true;
        process_file_if_exists(GlobalNamespace, false);
        m_reload_modules = save;
    }
    // XMS bootstrap needs the base libraries opened above; export_all is too early
    if (g_xms_on_init)
        g_xms_on_init(lua());
    m_stack_level = lua_gettop(lua());
    setvbuf(stderr, g_ca_stdout, _IOFBF, sizeof(g_ca_stdout));
}

void (*CScriptEngine::g_xms_on_init)(lua_State*) = nullptr;

void CScriptEngine::remove_script_process(const ScriptProcessor& process_id)
{
    CScriptProcessStorage::iterator I = m_script_processes.find(process_id);
    if (I != m_script_processes.end())
    {
        xr_delete((*I).second);
        m_script_processes.erase(I);
    }
}

bool CScriptEngine::load_file(const char* scriptName, const char* namespaceName)
{
    if (!process_file(scriptName))
        return false;
    string1024 initializerName;
    xr_strcpy(initializerName, scriptName);
    xr_strcat(initializerName, "_initialize");
    if (object(namespaceName, initializerName, LUA_TFUNCTION))
    {
        luabind::functor<void> f;
        R_ASSERT(functor(initializerName, f));
        f();
    }
    return true;
}

bool CScriptEngine::process_file_if_exists(LPCSTR file_name, bool warn_if_not_exist)
{
    const size_t string_length = xr_strlen(file_name);
    if (!warn_if_not_exist && no_file_exists(file_name, string_length))
        return false;
    string_path S, S1;
    if (m_reload_modules || (*file_name && !namespace_loaded(file_name)))
    {
        FS.update_path(S, "$game_scripts$", strconcat(sizeof(S1), S1, file_name, ".script"));
        if (!warn_if_not_exist && !FS.exist(S))
        {
            add_no_file(file_name, string_length);
            return false;
        }
        Msg("* Loading script: %s", S1);
        m_reload_modules = false;
        return load_file_into_namespace(S, *file_name ? file_name : GlobalNamespace);
    }
    return true;
}

bool CScriptEngine::process_file(LPCSTR file_name) { return process_file_if_exists(file_name, true); }
bool CScriptEngine::process_file(LPCSTR file_name, bool reload_modules)
{
    m_reload_modules = reload_modules;
    bool result = process_file_if_exists(file_name, true);
    m_reload_modules = false;
    return result;
}

bool CScriptEngine::function_object(LPCSTR function_to_call, luabind::object& object, int type)
{
    if (!xr_strlen(function_to_call))
        return false;
    string256 name_space = { 0 }, function = { 0 };
    parse_script_namespace(function_to_call, name_space, sizeof(name_space), function, sizeof(function));
    if (xr_strcmp(name_space, GlobalNamespace))
    {
        pstr file_name = strchr(name_space, '.');
        if (!file_name)
            process_file_if_exists(name_space, false);
        else
        {
            *file_name = 0;
            process_file_if_exists(name_space, false);
            *file_name = '.';
        }
    }
    if (!push_member(name_space, function, type))
        return false;
    object = luabind::object(luabind::from_stack(lua(), -1));
    lua_pop(lua(), 1);
    return true;
}

void CScriptEngine::add_script_process(const ScriptProcessor& process_id, CScriptProcess* script_process)
{
    VERIFY(m_script_processes.find(process_id) == m_script_processes.end());
    m_script_processes.insert_or_assign(process_id, script_process);
}

CScriptProcess* CScriptEngine::script_process(const ScriptProcessor& process_id) const
{
    auto it = m_script_processes.find(process_id);
    if (it != m_script_processes.end())
        return it->second;
    return nullptr;
}

void CScriptEngine::parse_script_namespace(pcstr name, pstr ns, size_t nsSize, pstr func, size_t funcSize)
{
    const char* p = strrchr(name, '.');
    if (!p)
    {
        xr_strcpy(ns, nsSize, GlobalNamespace);
        p = name - 1;
    }
    else
    {
        VERIFY(size_t(p - name + 1) <= nsSize);
        std::memcpy(ns, name, p - name);
        ns[p - name] = 0;
    }
    xr_strcpy(func, funcSize, p + 1);
}

bool CScriptEngine::no_file_exists(pcstr file_name, size_t string_length)
{
    if (m_no_files.empty())
        return false;
    if (m_no_files_stamp != FS.files_added())
    {
        m_no_files.clear();
        return false;
    }
    return m_no_files.contains(std::string_view(file_name, string_length));
}

void CScriptEngine::add_no_file(pcstr file_name, size_t string_length)
{
    // A script that makes up names without end must not grow the set without end.
    if (m_no_files.size() >= 4096 || m_no_files_stamp != FS.files_added())
    {
        m_no_files.clear();
        m_no_files_stamp = FS.files_added();
    }
    m_no_files.emplace(file_name, string_length);
}

void CScriptEngine::collect_all_garbage()
{
    lua_gc(lua(), LUA_GCCOLLECT, 0);
    lua_gc(lua(), LUA_GCCOLLECT, 0);
}

namespace
{
// configs\engine\script_memory.ltx
struct ScriptMemory
{
    u32 frame;
    Ivector2 headroom, pause;

    void Read(const Tuning::Section& in)
    {
        in(frame, "frame", 1, 1000000);
        in(headroom, "headroom", 1, 4096);
        in(pause, "pause", 1, 10000);
    }
};
const Tuning::Table<ScriptMemory> g_script_memory{"engine_script_memory"};
} // namespace

// The collector runs on the scripts' allocations alone: LuaJIT's incremental steps, each paid by the allocation that
// crossed the threshold, and a cycle once the heap has grown past what the last one left by the headroom. A step forced
// every frame on top (lua_gcstep 100: 100 KB of debt against the 60 KB the lamp hall's scripts allocate) kept a cycle
// running all the time - every live object marked over and over, 1.3 ms of the game thread a frame. The headroom is the
// heap's size within the limits of the table, and never more than half the low arena still free (without LJ_GC64 every
// state lives in it). A script that sets its own pause keeps it: the pacing stops for the state.
//
// A cycle gets its time of every frame: of the time the frame waits anyway (luaJIT_gcspare), and what that lacks from the
// allocations of the scripts (luaJIT_gcframe). What is left of it goes on in the next frames instead of landing in
// whichever one the scripts allocated most in.
u32 CScriptEngine::pace_garbage_collector(u32 spare)
{
    lua_State* L = lua();
    if (!L)
        return 0;
    const ScriptMemory& memory = *g_script_memory;
    const u32 taken = u32(luaJIT_gcspare(L, int(std::min(spare, memory.frame))));
    // A budget of nothing would be no budget: one step is left to the allocations.
    luaJIT_gcframe(L, int(memory.frame - std::min(taken, memory.frame - 1)));
    if (m_gc_pace_off)
        return taken;
    constexpr size_t megabyte = 1024 * 1024;
    const size_t heap = std::max<size_t>(size_t(lua_gc(L, LUA_GCCOUNT, 0)) * 1024, megabyte);
    size_t headroom = std::clamp(heap, size_t(memory.headroom.x) * megabyte, size_t(memory.headroom.y) * megabyte);
    luaJIT_LowMem arena;
    if (luaJIT_lowmem(&arena) > 0)
        headroom = std::min(headroom, (arena.reserved > arena.used ? arena.reserved - arena.used : 0) / 2);
    const int pause = std::clamp(int(100 + headroom * 100 / heap), memory.pause.x, memory.pause.y);
    const int previous = lua_gc(L, LUA_GCSETPAUSE, pause);
    if (m_gc_pace_set && previous != m_gc_pace_set)
    {
        lua_gc(L, LUA_GCSETPAUSE, previous);
        m_gc_pace_off = true;
        Msg("* [lua] a script set the collector's pause to %d: the engine's pacing stands aside", previous);
        return taken;
    }
    m_gc_pace_set = pause;
    return taken;
}

void CScriptEngine::on_error(lua_State*)
{
}

CScriptProcess* CScriptEngine::CreateScriptProcess(shared_str name, shared_str scripts)
{
    return xr_new<CScriptProcess>(this, name, scripts);
}

CScriptThread* CScriptEngine::CreateScriptThread(LPCSTR caNamespaceName, bool do_string, bool reload)
{
    auto thread = xr_new<CScriptThread>(this, caNamespaceName, do_string, reload);
    if (!thread->lua())
        xr_delete(thread);
    return thread;
}
