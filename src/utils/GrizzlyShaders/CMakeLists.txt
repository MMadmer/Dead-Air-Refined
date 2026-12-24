# A release-time tool, never shipped to a player: it compiles the renderer's shaders with the renderer's own library, so
# what the pack names and holds is what the game asks for. dxcompiler.dll lies beside it as beside the game's program.
add_executable(GrizzlyShaders)

target_sources(GrizzlyShaders PRIVATE GrizzlyShaders.cpp)

target_link_libraries(GrizzlyShaders PRIVATE xrVulkanShader)

set_target_properties(GrizzlyShaders PROPERTIES
    FOLDER "Utilities"
)
