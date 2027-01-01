# What the game does over the network, without its windows: the updates of the game and of modules, the Mod Browser's catalog, the
# content, the remote documents and the bug reports. A window polls a service through its snapshot and acts for it on the engine
# (the console, the quit); the services know neither.
add_library(xrServices OBJECT)

target_sources(xrServices PRIVATE
    BugReportConfig.h
    BugReportService.cpp
    BugReportService.h
    ContentService.cpp
    ContentService.h
    GameClient.h
    KeyStore.h
    Mirrors.cpp
    Mirrors.h
    ModCatalog.cpp
    ModCatalog.h
    ModOptOut.cpp
    ModOptOut.h
    ModRelease.cpp
    ModRelease.h
    ModUpdateService.cpp
    ModUpdateService.h
    RemoteConfig.cpp
    RemoteConfig.h
    UpdateService.cpp
    UpdateService.h
    UpdaterProgram.cpp
    UpdaterProgram.h
    Platform/Update.h
)

if (WIN32)
    target_sources(xrServices PRIVATE Platform/Windows/KeyStore.cpp)
else()
    find_package(OpenSSL 3 REQUIRED COMPONENTS Crypto)
    target_sources(xrServices PRIVATE Platform/Linux/KeyStore.cpp)
    target_link_libraries(xrServices PUBLIC OpenSSL::Crypto)
endif()

target_include_directories(xrServices
    PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_SOURCE_DIR}/src"
)

target_link_libraries(xrServices
    PRIVATE
    xrContentSync
    xrCore
    xrNet
)

target_precompile_headers(xrServices
    PRIVATE
    stdafx.h
)
