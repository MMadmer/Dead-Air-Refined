# A release-time tool, never shipped to a player: it cuts chunk maps, compares two builds of a program and checks an
# update pack with xrContentSync's own code, so the builder and every client cut and read alike.
add_executable(GrizzlyDelta)

target_sources(GrizzlyDelta PRIVATE GrizzlyDelta.cpp ImageDiff.cpp ImageDiff.h
    "${CMAKE_SOURCE_DIR}/packaging/dead-air-x64/installer/Workers.cpp")

target_link_libraries(GrizzlyDelta PRIVATE xrContentSync)

set_target_properties(GrizzlyDelta PROPERTIES
    FOLDER "Utilities"
)
