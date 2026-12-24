include_guard()

set(XRAY_SDK_INCLUDE_DIR "${CMAKE_SOURCE_DIR}/sdk/include")

set(MEMORY_ALLOCATOR "mimalloc" CACHE STRING "Use specific memory allocator (mimalloc/standard)")
set_property(CACHE MEMORY_ALLOCATOR PROPERTY STRINGS "mimalloc" "standard")
if (XRAY_USE_ASAN)
    set(MEMORY_ALLOCATOR "standard")
endif()

# The libraries that come built.
include(XRay.Dependencies.${CMAKE_SYSTEM_NAME})
