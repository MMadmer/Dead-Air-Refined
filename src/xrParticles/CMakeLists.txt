add_library(xrParticles OBJECT)

target_sources_grouped(
    TARGET xrParticles
    NAME "Kernel"
    FILES
    "stdafx.h"
    "stdafx.cpp"
)

target_sources_grouped(
    TARGET xrParticles
    NAME "Particles"
    FILES
    "noise.cpp"
    "noise.h"
    "particle.h"
    "particle_actions.cpp"
    "particle_actions.h"
    "particle_domain.cpp"
    "particle_domain.h"
    "particle_effect.cpp"
    "particle_effect.h"
    "particle_program.cpp"
    "particle_program.h"
    "particle_span.h"
)

target_include_directories(xrParticles
    PRIVATE
    "${CMAKE_SOURCE_DIR}/src"
    "${CMAKE_SOURCE_DIR}/Externals"
)

target_link_libraries(xrParticles
    PRIVATE
    xrCore
)

target_precompile_headers(xrParticles
    PRIVATE
    stdafx.h
)
