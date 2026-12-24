# The programs an installation has beside the game (docs/dead-air/AUTO_UPDATE.md). They replace and remove the game's files, so
# they use none of them: DeadAirUpdater is run from a cache and, as the installer's fetcher of the content, from a temporary
# folder.
include(XRay.Alone)

xray_alone(zlibstatic)
xray_alone(zstd_decoder)
xray_alone(xrNet LINK bcrypt winhttp)
xray_alone(xrContentSync LINK xrNet_alone zstd_decoder_alone zlibstatic_alone)

function(add_installed_program target file description)
    set(PROGRAM_FILE "${file}")
    set(PROGRAM_DESCRIPTION "${description}")
    configure_file(program.rc.in "${target}.rc" @ONLY)
    set_property(SOURCE "${CMAKE_CURRENT_BINARY_DIR}/${target}.rc" APPEND PROPERTY OBJECT_DEPENDS
        "${CMAKE_SOURCE_DIR}/src/xrCore/ProductVersion.h"
    )
    add_executable(${target} WIN32 EXCLUDE_FROM_ALL "${CMAKE_CURRENT_BINARY_DIR}/${target}.rc" ${ARGN})
    set_target_properties(${target} PROPERTIES OUTPUT_NAME "${file}" FOLDER "Installer")
    target_compile_definitions(${target} PRIVATE UNICODE _UNICODE)
    get_target_property(options ${target} COMPILE_OPTIONS)
    list(REMOVE_ITEM options /W3)
    set_property(TARGET ${target} PROPERTY COMPILE_OPTIONS
        "${options}"
        "$<$<COMPILE_LANGUAGE:CXX>:/W4;/WX;/external:I${CMAKE_SOURCE_DIR}/Externals;/external:W0>"
        "$<$<COMPILE_LANGUAGE:C>:/w>"
    )
    target_include_directories(${target} PRIVATE "${CMAKE_SOURCE_DIR}/src")
    target_link_libraries(${target} PRIVATE shell32 user32)
    xray_runs_alone(${target})
endfunction()

add_installed_program(DeadAirLauncher "Uninstall Dead Air Refined" "Dead Air: Refined uninstaller" UninstallLauncher.cpp)

set(_minizip "${CMAKE_SOURCE_DIR}/Externals/zlib/contrib/minizip")
add_installed_program(DeadAirUpdater "DeadAirUpdater" "Dead Air: Refined updater"
    DeadAirUpdater.cpp
    "${_minizip}/ioapi.c"
    "${_minizip}/iowin32.c"
    "${_minizip}/unzip.c"
)
target_compile_definitions(DeadAirUpdater PRIVATE "$<$<COMPILE_LANGUAGE:C>:_CRT_SECURE_NO_WARNINGS>")
target_link_libraries(DeadAirUpdater PRIVATE xrContentSync_alone)
