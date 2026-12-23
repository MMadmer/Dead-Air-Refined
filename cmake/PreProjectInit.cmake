include_guard()

# Debug: the asserts and no optimisation. Dev: optimised as Release without link-time code generation, linked in
# seconds, for the work between releases. Release: what ships.
set(CMAKE_CONFIGURATION_TYPES Debug Dev Release)
set(CMAKE_DEFAULT_BUILD_TYPE Release)

# https://cmake.org/cmake/help/latest/manual/cmake-policies.7.html
foreach (_policy CMP0129 CMP0138 CMP0149 CMP0162 CMP0164 CMP0194)
    if (POLICY ${_policy})
        cmake_policy(SET ${_policy} NEW)
        set(CMAKE_POLICY_DEFAULT_${_policy} NEW)
    endif()
endforeach()
set(CMAKE_POLICY_DEFAULT_CMP0069 NEW)

include(utils)
