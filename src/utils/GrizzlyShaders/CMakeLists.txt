# A release-time tool, never shipped to a player: it compiles the renderer's shaders with the renderer's own library, so
# what the pack names and holds is what the game asks for. dxcompiler.dll lies beside it as beside the game's program.
add_executable(GrizzlyShaders)

# The library speaks to the compiler in UTF-16 by the core's functions; the tool takes that one file of the core.
target_sources(GrizzlyShaders PRIVATE GrizzlyShaders.cpp "${CMAKE_SOURCE_DIR}/src/xrCore/Platform/Windows/WideText.cpp")
target_include_directories(GrizzlyShaders PRIVATE "${CMAKE_SOURCE_DIR}/src")

target_link_libraries(GrizzlyShaders PRIVATE xrVulkanShader)

set_target_properties(GrizzlyShaders PROPERTIES
    FOLDER "Utilities"
)
