# What a person holds, wears or presses: the keyboard, the mouse, the gamepads and the outputs of sound, on threads of their own
# (docs/dead-air/DEVICES.md).
add_library(xrDevices OBJECT)

target_sources(xrDevices PRIVATE
    Ages.h
    Event.h
    EventQueue.cpp
    EventQueue.h
    Gamepad.h
    GamepadOutput.cpp
    GamepadOutput.h
    Gamepads.cpp
    Gamepads.h
    Input.cpp
    Input.h
    KeyTimes.cpp
    KeyTimes.h
    Listed.h
    Motion.h
    PadWishes.cpp
    PadWishes.h
    SoundOutputs.cpp
    SoundOutputs.h
    Platform/KeyListener.h
)

if (WIN32)
    set(_listener Platform/Windows/KeyListener.cpp)
else()
    set(_listener Platform/Linux/KeyListener.cpp)
endif()
target_sources(xrDevices PRIVATE ${_listener})
# The words of the systems' headers stay in the file that takes them.
set_source_files_properties(${_listener} PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)

target_include_directories(xrDevices
    PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_SOURCE_DIR}/src"
)

target_link_libraries(xrDevices
    PRIVATE
    xrCore
    OpenAL::OpenAL
    SDL3::SDL3
)

target_precompile_headers(xrDevices
    PRIVATE
    stdafx.h
)
