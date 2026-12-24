cmake_minimum_required(VERSION 3.23)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(PreProjectInit)

project(Grizzly
    DESCRIPTION "Grizzly, the engine of Dead Air: Refined"
    HOMEPAGE_URL "https://github.com/MMadmer/Dead-Air-Refined"
    LANGUAGES CXX C
)

# CMake 4.x can double-encode the Russian /showIncludes prefix.
# Ninja then silently loses all header dependencies.
set(_xray_msvc_russian_showincludes_mojibake "╨Я╤А╨╕╨╝╨╡╤З╨░╨╜╨╕╨╡: ╨▓╨║╨╗╤О╤З╨╡╨╜╨╕╨╡ ╤Д╨░╨╣╨╗╨░:  ")
if (MSVC AND CMAKE_GENERATOR MATCHES "^Ninja" AND
    CMAKE_CXX_CL_SHOWINCLUDES_PREFIX STREQUAL "${_xray_msvc_russian_showincludes_mojibake}")
    set(CMAKE_C_CL_SHOWINCLUDES_PREFIX "Примечание: включение файла:  ")
    set(CMAKE_CXX_CL_SHOWINCLUDES_PREFIX "Примечание: включение файла:  ")
    set(CMAKE_CL_SHOWINCLUDES_PREFIX "Примечание: включение файла:  ")
endif()
unset(_xray_msvc_russian_showincludes_mojibake)

include(XRay.Build)
include(XRay.Dependencies)

# Link-time code generation is the engine's: the libraries keep their own objects, and a link does not make their code again.
set(_ipo "${CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE}")
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE OFF)
add_subdirectory(Externals)
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE "${_ipo}")
unset(_ipo)

enable_testing()
add_subdirectory(src)
if (WIN32)
    add_subdirectory(packaging/dead-air-x64/installer)
else()
    add_subdirectory(packaging/dead-air-x64/linux)
endif()
include(XRay.Tests)
