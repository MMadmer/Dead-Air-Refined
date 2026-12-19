# A release-time tool, never shipped to a player: it packs a gamedata tree into an .xdb0 archive with the engine's own
# index record, checksum and index coder, so what is written is what CLocatorAPI reads.
add_executable(GrizzlyPack)

target_sources(GrizzlyPack PRIVATE GrizzlyPack.cpp)

target_include_directories(GrizzlyPack PRIVATE "${CMAKE_SOURCE_DIR}/src")

target_link_libraries(GrizzlyPack PRIVATE xrCore LZO::LZO)

set_target_properties(GrizzlyPack PROPERTIES
    FOLDER "Utilities"
)
