# A warning in the engine's own code stops the build. What a module gives today is waived here by its number, and the list only
# shrinks: a module that is not named gives no warning at all, and none is added.
#
#   4244, 4267   a value is kept in a smaller type: a size in u32, a double in float
#   4250         a function comes from one base of several, as the game's objects are put together
#
#   cmake --preset windows-x64 -DXRAY_SHOW_WAIVED=ON        shows what is waived; no warning stops that build
include_guard()

option(XRAY_SHOW_WAIVED "Show the warnings that are waived, and let none stop the build" OFF)

set(_waived_xrCore 4244 4267)
set(_waived_xrEngine 4244 4267)
set(_waived_xrUICore 4244 4267)
set(_waived_xrRender 4244 4267)
set(_waived_xrGame 4244 4267 4250)
set(_waived_GrizzlyTests 4244 4267 4250)
set(_waived_GrizzlyFuzz 4244 4267)
set(_waived_GrizzlyFuzzGame 4244 4267 4250)

# Headers that are not the engine's own: the libraries', and those the shaders share with it, which are written in their language.
set(_foreign "/external:I${CMAKE_SOURCE_DIR}/Externals" "/external:I${CMAKE_SOURCE_DIR}/sdk"
    "/external:I${CMAKE_SOURCE_DIR}/packaging" /external:W0)

function(xray_warnings folder)
    get_property(targets DIRECTORY "${folder}" PROPERTY BUILDSYSTEM_TARGETS)
    foreach (target IN LISTS targets)
        get_target_property(type ${target} TYPE)
        if (type STREQUAL "UTILITY" OR type STREQUAL "INTERFACE_LIBRARY")
            continue()
        endif()
        set(options ${_foreign})
        if (NOT XRAY_SHOW_WAIVED)
            list(TRANSFORM _waived_${target} PREPEND "/wd" OUTPUT_VARIABLE waived)
            list(APPEND options ${waived} $<$<NOT:$<CONFIG:Debug>>:/WX>)
        endif()
        target_compile_options(${target} PRIVATE "$<$<COMPILE_LANGUAGE:C,CXX>:${options}>")
        # The runtime library calls sscanf and fopen deprecated in favour of its own; they are standard and stay.
        target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS)
    endforeach()
    get_property(folders DIRECTORY "${folder}" PROPERTY SUBDIRECTORIES)
    foreach (inner IN LISTS folders)
        xray_warnings("${inner}")
    endforeach()
endfunction()

xray_warnings("${CMAKE_CURRENT_SOURCE_DIR}")
