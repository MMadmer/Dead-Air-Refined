# The setup an installation on Linux is made, repaired and removed with (docs/dead-air/LINUX.md). It replaces the game's files, so
# it uses none of them.
add_executable(DeadAirSetup Setup.cpp ../installer/Workers.cpp)
target_include_directories(DeadAirSetup PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(DeadAirSetup PRIVATE xrContentSync SDL3::SDL3)
set_target_properties(DeadAirSetup PROPERTIES OUTPUT_NAME "dead-air-setup" FOLDER "Installer")
xray_split_symbols(DeadAirSetup)
