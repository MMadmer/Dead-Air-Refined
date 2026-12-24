# What ctest runs: the suites of GrizzlyTests and the checks that need no engine.
#   cmake --build --preset windows-x64-dev --target GrizzlyTests
#   ctest --preset windows-x64-dev [-L golden] [-R "^xms$"]
# The labels: unit; golden (compared with src/tests/golden); gamedata (reads a game, skipped without one); bench (times: a preset
# of their own); scripts (Lua and Python over the repository); shaders.
set(GRIZZLY_TESTS_GAME "" CACHE PATH "A game's folder for the tests that read one: its database is only read")
set(GRIZZLY_TESTS_UNPACKED "" CACHE PATH "The game's archives, unpacked into configs, xtra and dar2 of one folder")

# (Empty: every suite there is.)
get_property(_suites GLOBAL PROPERTY GRIZZLY_TESTS_SUITES)
file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/tests/suites-$<CONFIG>.cmake" CONTENT "set(GRIZZLY_TESTS \"$<TARGET_FILE:GrizzlyTests>\")
set(GRIZZLY_TESTS_FOLDER \"${CMAKE_SOURCE_DIR}/src/tests\")
set(GRIZZLY_TESTS_GAME \"${GRIZZLY_TESTS_GAME}\")
set(GRIZZLY_TESTS_SUITES \"${_suites}\")
include(\"${CMAKE_SOURCE_DIR}/src/tests/suites.cmake\")
")
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/tests/suites.cmake" @ONLY CONTENT [[
include("@CMAKE_BINARY_DIR@/tests/suites-${CTEST_CONFIGURATION_TYPE}.cmake")
]])
set_property(DIRECTORY APPEND PROPERTY TEST_INCLUDE_FILES "${CMAKE_BINARY_DIR}/tests/suites.cmake")

# A check of the repository: what it runs, from the root of the sources.
function(grizzly_check name)
    cmake_parse_arguments(PARSE_ARGV 1 _check "LUA" "TIMEOUT" "LABELS;COMMAND")
    add_test(NAME ${name} WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}" COMMAND ${_check_COMMAND})
    set_tests_properties(${name} PROPERTIES LABELS "${_check_LABELS}" TIMEOUT ${_check_TIMEOUT} SKIP_RETURN_CODE 77)
    if (_check_LUA)
        set_tests_properties(${name} PROPERTIES FIXTURES_REQUIRED luajit)
    endif()
endfunction()

find_package(Python3 COMPONENTS Interpreter QUIET)
if (Python3_Interpreter_FOUND)
    # The scripts run in the engine's own LuaJIT, built as a library.
    add_test(NAME luajit_library COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}" --config $<CONFIG> --target LuaJIT)
    set_tests_properties(luajit_library PROPERTIES LABELS scripts FIXTURES_SETUP luajit TIMEOUT 900)
    set(_lua "${Python3_EXECUTABLE}" tools/nq/run_lua.py)
    grizzly_check(quests LUA LABELS scripts TIMEOUT 120 COMMAND ${_lua} tools/nq/test_examples.lua)
    grizzly_check(pda_layout LUA LABELS scripts TIMEOUT 120 COMMAND ${_lua} tools/nq/test_pda_layout.lua)
    grizzly_check(item_scripts LUA LABELS scripts TIMEOUT 120 COMMAND ${_lua} tools/items/test_item_scripts.lua)
    grizzly_check(radio_scripts LUA LABELS scripts TIMEOUT 120 COMMAND ${_lua} tools/radio/test_radio_scripts.lua)

    grizzly_check(item_catalog LABELS scripts TIMEOUT 120 COMMAND "${Python3_EXECUTABLE}" tools/items/make_item_catalog.py --check)
    grizzly_check(mod_catalog LABELS scripts TIMEOUT 300 COMMAND "${Python3_EXECUTABLE}" tools/catalog/catalog.py selftest)
    grizzly_check(mod_catalog_workflow LABELS scripts TIMEOUT 900 COMMAND "${Python3_EXECUTABLE}" tools/catalog/test_accept.py)
    grizzly_check(save_transaction LABELS scripts TIMEOUT 60
        COMMAND "${Python3_EXECUTABLE}" tools/qa/serializer-compat/transaction_fault_model.py)
    grizzly_check(save_crash_states LABELS scripts TIMEOUT 60
        COMMAND "${Python3_EXECUTABLE}" tools/qa/serializer-compat/crash_state_model.py)
    set(_unpacked "${GRIZZLY_TESTS_UNPACKED}")
    if (NOT _unpacked)
        set(_unpacked none)
    endif()
    grizzly_check(documents LABELS scripts TIMEOUT 300 COMMAND "${Python3_EXECUTABLE}" tools/check/docs.py)
    grizzly_check(renderer_names LABELS scripts TIMEOUT 120 COMMAND "${Python3_EXECUTABLE}" tools/vulkan_native/gates.py names)
    grizzly_check(option_hints LABELS scripts TIMEOUT 120
        COMMAND "${Python3_EXECUTABLE}" tools/qa/Check-OptionHints.py --stock "${_unpacked}")
    grizzly_check(shader_linkage LABELS shaders TIMEOUT 1800
        COMMAND "${Python3_EXECUTABLE}" tools/qa/Check-ShaderLinkage.py --unpack "${_unpacked}")
    if (_unpacked STREQUAL none)
        set_tests_properties(shader_linkage PROPERTIES DISABLED TRUE)
    endif()
endif()

find_program(GRIZZLY_PWSH pwsh)
mark_as_advanced(GRIZZLY_PWSH)
if (GRIZZLY_PWSH)
    grizzly_check(quest_catalog LABELS scripts TIMEOUT 120
        COMMAND "${GRIZZLY_PWSH}" -NoProfile -NonInteractive -File tools/qa/Test-NqCatalogParity.ps1)
endif()
