// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// What the compilers of the engine say in words of their own.
#ifdef _MSC_VER
#include <intrin.h>
#define NO_INLINE               __declspec(noinline)
#define FORCE_INLINE            __forceinline
#define DEBUG_BREAK             __debugbreak()
#define XR_ASSUME(expr)         __assume(expr)
#define XR_NOVTABLE             __declspec(novtable)
#else
#include <x86intrin.h>
#define NO_INLINE               __attribute__((noinline))
#define FORCE_INLINE            inline __attribute__((always_inline))
#define DEBUG_BREAK             __builtin_debugtrap()
#define XR_ASSUME(expr)         __builtin_assume(expr)
#define XR_NOVTABLE
#endif

// Instructions beyond those of any x64 processor, for the one function behind it: the caller asks the CPU's flags first.
#ifdef _MSC_VER
#define XR_TARGET(features)
#else
#define XR_TARGET(features) __attribute__((target(features)))
#endif

// Where the function that asks was called from.
#ifdef _MSC_VER
#include <intrin.h>
#define RETURN_ADDRESS() _ReturnAddress()
#else
#define RETURN_ADDRESS() __builtin_return_address(0)
#endif

// XXX: remove IC/ICF/ICN
#define IC                      inline
#define ICF                     FORCE_INLINE
#define ICN                     NO_INLINE

#define UNUSED(...) (void)(__VA_ARGS__)

#if !defined(DEBUG) && defined(_DEBUG)
#define DEBUG
#endif
