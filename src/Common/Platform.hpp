#pragma once

// The engine runs on one platform: Windows x64, built by MSVC.
#include "Common/Compiler.inl"
#include "Common/PlatformWindows.inl"

#ifdef XRAY_STATIC_BUILD
#   define _XRAY_STATIC_BUILD_MARKER "static"
#else
#   define _XRAY_STATIC_BUILD_MARKER "shared"
#endif

#if defined(NDEBUG)
#   define XRAY_BUILD_CONFIGURATION "Release"
#elif defined(MIXED)
#   define XRAY_BUILD_CONFIGURATION "Mixed"
#elif defined(DEBUG)
#   define XRAY_BUILD_CONFIGURATION "Debug"
#else
#   error Unknown configuration
#endif

#define XRAY_BUILD_CONFIGURATION2 "Windows 64-bit, " _XRAY_STATIC_BUILD_MARKER
