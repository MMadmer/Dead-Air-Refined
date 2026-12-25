// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// The loops over arrays that are compiled three times - for SSE2, which every x64 processor has, for AVX2 and for
// AVX-512 - and chosen once, by the processor the game runs on.
//
//   Cull.h             struct CullKernels { u32 (*boxes)(...); };  XR_KERNELS(CullKernels, cull)
//   Cull.kernels.cpp   includes Cull.h and xrCore/Simd/Lanes.h; holds the loops and `const CullKernels cull{ ... }`
//   CMakeLists.txt     xray_kernels(xrCDB Cull.kernels.cpp), with TO_AVX2 before the files that stop at it
//   where it is used   simd::cull->boxes(...)
//
// A *.kernels.cpp is compiled with instructions the processor may lack. An inline function of a common header would be
// compiled with them too, and of its copies the linker keeps one for the whole program. So such a file includes Lanes.h,
// <cstdint>, <cstddef> and headers that declare and define no function; tools/check/layers.py holds it to that.
//
// Every level gives the same answer to the last bit. A table that does not says so.

#ifdef XR_LEVEL

#define XR_KERNELS(Table, name) \
    namespace simd::XR_LEVEL    \
    {                           \
    extern const Table name;    \
    }
#define XR_KERNELS_TO_AVX2 XR_KERNELS

#else

namespace simd
{
enum class Level : unsigned char
{
    Base,
    Avx2,
    Avx512, // with what came after its first processors: Ice Lake, Zen 4 and later
};

inline constexpr Level LEVELS[]{ Level::Base, Level::Avx2, Level::Avx512 };

// The highest one the processor and the system have; GRIZZLY_SIMD=base, avx2 or avx512 of the environment lowers it.
[[nodiscard]] Level level() noexcept;
[[nodiscard]] const char* name(Level level) noexcept;

template <typename Table>
class Kernels
{
    const Table* m_levels[std::size(LEVELS)];
    const Table* m_used;

public:
    Kernels(const Table& base, const Table& avx2, const Table& avx512) noexcept
        : m_levels{ &base, &avx2, &avx512 }, m_used(m_levels[size_t(level())])
    {}
    const Table* operator->() const noexcept { return m_used; }
    // For the tests, which hold the levels to one another.
    const Table& at(Level level) const noexcept { return *m_levels[size_t(level)]; }
};
} // namespace simd

#define XR_KERNELS_OF(level, Table, name) \
    namespace simd::level                 \
    {                                     \
    extern const Table name;              \
    }

#define XR_KERNELS(Table, name)                                               \
    XR_KERNELS_OF(base, Table, name)                                          \
    XR_KERNELS_OF(avx2, Table, name)                                          \
    XR_KERNELS_OF(avx512, Table, name)                                        \
    namespace simd                                                            \
    {                                                                         \
    inline const Kernels<Table> name{ base::name, avx2::name, avx512::name }; \
    }

// Of loops that nothing beyond AVX2 makes faster.
#define XR_KERNELS_TO_AVX2(Table, name)                                       \
    XR_KERNELS_OF(base, Table, name)                                          \
    XR_KERNELS_OF(avx2, Table, name)                                          \
    namespace simd                                                            \
    {                                                                         \
    inline const Kernels<Table> name{ base::name, avx2::name, avx2::name };   \
    }

#endif
