include_guard()

set(XRAY_SDK_INCLUDE_DIR "${CMAKE_SOURCE_DIR}/sdk/include")

set(MEMORY_ALLOCATOR "mimalloc" CACHE STRING "Use specific memory allocator (mimalloc/standard)")
set_property(CACHE MEMORY_ALLOCATOR PROPERTY STRINGS "mimalloc" "standard")
if (XRAY_USE_ASAN)
    set(MEMORY_ALLOCATOR "standard")
endif()

# The libraries inside the program, the same ones on every system.
set(XRAY_LINKED_LICENSES
    "LuaJIT|LuaJIT/COPYRIGHT"
    "luabind|luabind/LICENSE"
    "Jolt Physics|jolt/LICENSE"
    "SDL 3|SDL/LICENSE.txt"
    "litehtml|litehtml/LICENSE"
    "litehtml: Gumbo|litehtml/src/gumbo/LICENSE"
    "Dear ImGui|imgui/LICENSE.txt"
    "mimalloc|mimalloc/LICENSE"
    "Parallel Hashmap|parallel_hashmap/LICENSE"
    "stb|stb/LICENSE"
    "zlib|zlib/LICENSE"
    "Zstandard, decoder|zstd/LICENSE"
)

# xray_join_licenses("<title>|<file under Externals>" ...)
# The terms of the vendored libraries, those that lie beside the program first, in one file that ships with it.
set(XRAY_THIRD_PARTY_LICENSES "${CMAKE_BINARY_DIR}/ThirdPartyLicenses.txt")
function(xray_join_licenses)
    set(_licenses "Third-party libraries shipped with Dead Air: Refined, under the terms of their authors.\n")
    string(REPEAT "=" 100 _rule)
    foreach(_license IN LISTS ARGN XRAY_LINKED_LICENSES)
        string(REPLACE "|" ";" _license "${_license}")
        list(GET _license 0 _title)
        list(GET _license 1 _path)
        file(READ "${CMAKE_SOURCE_DIR}/Externals/${_path}" _text)
        string(APPEND _licenses "\n${_rule}\n${_title}\n${_rule}\n\n${_text}\n")
    endforeach()
    file(GENERATE OUTPUT "${XRAY_THIRD_PARTY_LICENSES}" CONTENT "${_licenses}")
endfunction()

# The libraries that come built.
include(XRay.Dependencies.${CMAKE_SYSTEM_NAME})
