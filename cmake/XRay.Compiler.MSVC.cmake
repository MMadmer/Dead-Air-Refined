include_guard()

set(CMAKE_VS_USE_DEBUG_LIBRARIES "$<CONFIG:Debug>")

# CMake's own defaults for exceptions and the debug information give way to the ones below.
string(REGEX REPLACE "/EH[a-z]+" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
foreach (_language C CXX)
    string(REGEX REPLACE "/Z(7|i|I)" "" CMAKE_${_language}_FLAGS_DEBUG "${CMAKE_${_language}_FLAGS_DEBUG}")
    set(CMAKE_${_language}_FLAGS_RELEASE "/O2 /Ob3 /Gw")
    set(CMAKE_${_language}_FLAGS_DEV "/O2 /Ob2")
endforeach()

# The program is compiled for any x64 processor (PROJECT_RULES.md): no /arch.
add_compile_options(
    /EHsc
    /Zi # debug information in every configuration
    /Zc:inline # no copy of an inline function in an object nothing of which calls it
    # CMake (CMP0092) names no level, and the compiler's default hides the uninitialised variables (C4700). The modules that
    # keep to the higher one are listed in XRay.Warnings.cmake.
    $<IF:$<BOOL:$<TARGET_PROPERTY:XRAY_STRICT>>,/W4,/W3>
)

# The time in the head of a Release program is a hash of what it holds, not the hour of its build, and the path of its symbols
# is their name.
add_compile_options("$<$<AND:$<CONFIG:Release>,$<COMPILE_LANGUAGE:C,CXX>>:/Brepro>")
add_link_options("$<$<CONFIG:Release>:/Brepro;/PDBALTPATH:%_PDB%>")

set(CMAKE_EXE_LINKER_FLAGS_DEV "/INCREMENTAL")
set(CMAKE_SHARED_LINKER_FLAGS_DEV "/INCREMENTAL")
set(CMAKE_EXE_LINKER_FLAGS_RELEASE "/INCREMENTAL:NO")
set(CMAKE_SHARED_LINKER_FLAGS_RELEASE "/INCREMENTAL:NO")
add_link_options(
    /DEBUG:FULL
    $<$<CONFIG:Release>:/OPT:REF>
    $<$<CONFIG:Release>:/OPT:ICF>
    $<$<CONFIG:Release>:/CGTHREADS:8>
)

include(XRay.Sanitizer)
