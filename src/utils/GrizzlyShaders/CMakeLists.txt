# A release-time tool, never shipped to a player: it compiles the renderer's shaders with the renderer's own library, so
# what the pack names and holds is what the game asks for. DXC's library lies beside it as beside the game's program.
add_executable(GrizzlyShaders)

target_sources(GrizzlyShaders PRIVATE GrizzlyShaders.cpp)
target_include_directories(GrizzlyShaders PRIVATE "${CMAKE_SOURCE_DIR}/src")

target_link_libraries(GrizzlyShaders PRIVATE xrCore xrVulkanShader)
xray_stage_shader_compiler(GrizzlyShaders)

set_target_properties(GrizzlyShaders PROPERTIES
    FOLDER "Utilities"
)
