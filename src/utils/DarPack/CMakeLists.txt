# A release-time tool, never shipped to a player: it packs a gamedata tree into an .xdb0 archive with the engine's own
# index record, checksum and index coder, so what is written is what CLocatorAPI reads.
add_executable(DarPack)

target_sources(DarPack PRIVATE DarPack.cpp)

target_include_directories(DarPack PRIVATE "${CMAKE_SOURCE_DIR}/src")

target_link_libraries(DarPack PRIVATE xrCore LZO::LZO)

set_target_properties(DarPack PROPERTIES
    FOLDER "Utilities"
)
