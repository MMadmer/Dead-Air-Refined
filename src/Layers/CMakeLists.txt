add_subdirectory(xrAPI)

if (WIN32)
    # The game's one renderer: the Vulkan module (xrRender_R6.dll) and its core libraries.
    add_subdirectory(Vulkan)
endif()
