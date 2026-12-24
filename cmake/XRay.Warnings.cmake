# A warning in the engine's own code stops the build, and none is hidden: neither here nor by a pragma in the sources.
include_guard()

# These modules keep to the fourth level.
set(_strict xrAICore xrAssets xrCDB xrContentSync xrMaterialSystem xrNav xrNet xrParticles xrPhysics xrScriptEngine xrServices xrSound
    xrVoxel)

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
        if (target IN_LIST _strict)
            set_target_properties(${target} PROPERTIES XRAY_STRICT ON)
        endif()
        target_compile_options(${target} PRIVATE "$<$<COMPILE_LANGUAGE:C,CXX>:${_foreign};$<$<NOT:$<CONFIG:Debug>>:/WX>>")
        # The runtime library calls sscanf and fopen deprecated in favour of its own; they are standard and stay.
        target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS)
    endforeach()
    get_property(folders DIRECTORY "${folder}" PROPERTY SUBDIRECTORIES)
    foreach (inner IN LISTS folders)
        xray_warnings("${inner}")
    endforeach()
endfunction()

xray_warnings("${CMAKE_CURRENT_SOURCE_DIR}")
