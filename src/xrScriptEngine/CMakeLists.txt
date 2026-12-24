add_library(xrScriptEngine OBJECT)

target_sources_grouped(
    TARGET xrScriptEngine
    NAME "Debug"
    FILES
    script_profiler.cpp
    script_profiler.hpp
    script_profiler_portions.hpp
)

target_sources_grouped(
    TARGET xrScriptEngine
    NAME "Engine"
    FILES
    BindingsDumper.cpp
    BindingsDumper.hpp
    FlatMapConverter.hpp
    Functor.hpp
    script_engine.cpp
    script_engine.hpp
    script_enum.hpp
    script_function.cpp
    script_function.hpp
    script_call.hpp
    script_method.cpp
    script_method.hpp
    script_protect.cpp
    script_protect.hpp
    script_space.hpp
    script_space_forward.hpp
    ScriptEngineScript.cpp
    ScriptEngineScript.hpp
)

target_sources_grouped(
    TARGET xrScriptEngine
    NAME "Export"
    FILES
    ScriptExporter.cpp
    ScriptExporter.hpp
    ScriptExportMacros.hpp
)

target_sources_grouped(
    TARGET xrScriptEngine
    NAME "Kernel"
    FILES
    pch.cpp
    pch.hpp
    xrScriptEngine.hpp
)

target_sources_grouped(
    TARGET xrScriptEngine
    NAME "Process"
    FILES
    script_process.cpp
    script_process.hpp
)

target_sources_grouped(
    TARGET xrScriptEngine
    NAME "ScriptCallbackEx"
    FILES
    script_callback_ex.h
)

target_sources_grouped(
    TARGET xrScriptEngine
    NAME "Thread"
    FILES
    script_thread.cpp
    script_thread.hpp
)

target_sources_grouped(
    TARGET xrScriptEngine
    NAME "Libraries"
    FILES
    Libraries/Licences.txt
    Libraries/LuaLibraries.cpp
    Libraries/LuaLibraries.hpp
    Libraries/lfs.c
    Libraries/lfs.h
    Libraries/lua_marshal.c
    Libraries/lua_pack.c
)
set_source_files_properties(Libraries/lfs.c Libraries/lua_marshal.c Libraries/lua_pack.c PROPERTIES
    SKIP_PRECOMPILE_HEADERS ON
    SKIP_UNITY_BUILD_INCLUSION ON
)

# (It reads the tables of the virtual machine through its internal headers.)
set_source_files_properties(script_method.cpp PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)

target_include_directories(xrScriptEngine
    PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_SOURCE_DIR}/src"
    "${CMAKE_SOURCE_DIR}/Externals"
)

target_link_libraries(xrScriptEngine
    PUBLIC
    xrLuabind

    PRIVATE
    xrCore
)

target_precompile_headers(xrScriptEngine
    PRIVATE
    pch.hpp
)
