# The packers of a release run on the computer a release is made on, Windows alone.
if (WIN32)
    add_subdirectory(GrizzlyDelta)
    add_subdirectory(GrizzlyPack)
endif()
add_subdirectory(GrizzlyShaders)
add_subdirectory(GrizzlySound)
