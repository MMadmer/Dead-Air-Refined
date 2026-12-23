#pragma once

// The engine runs on one platform: Windows x64, built by MSVC.
#include "Common/Compiler.inl"
#include "Common/PlatformWindows.inl"

#if defined(NDEBUG)
#   define XRAY_BUILD_CONFIGURATION "Release"
#elif defined(DEBUG)
#   define XRAY_BUILD_CONFIGURATION "Debug"
#else
#   error Unknown configuration
#endif

#define XRAY_BUILD_CONFIGURATION2 "Windows 64-bit"
