# A release-time tool, never shipped to a player: it cuts the chunk map published beside a content
# bundle, with xrContentSync's chunker, so the builder and every client cut at the same places.
add_executable(GrizzlyDelta)

target_sources(GrizzlyDelta PRIVATE GrizzlyDelta.cpp)

target_link_libraries(GrizzlyDelta PRIVATE xrContentSync bcrypt)

set_target_properties(GrizzlyDelta PROPERTIES
    FOLDER "Utilities"
)
