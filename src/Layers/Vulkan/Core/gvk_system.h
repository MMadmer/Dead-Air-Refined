// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The system's display objects (adapters, outputs, the factory that enumerates them) for the few units that
// enumerate adapters and set gamma. Temporary: adapter and display-mode enumeration of the project's own
// replaces it, and this header goes with it.
#pragma once

#include "gvk.h"

#include <dxgi1_6.h>

namespace gvk
{
using SystemDevice = ::IDXGIDevice;
using AdapterDesc = ::DXGI_ADAPTER_DESC1;
using OutputDesc = ::DXGI_OUTPUT_DESC;
using GammaControl = ::DXGI_GAMMA_CONTROL;
using GammaControlCapabilities = ::DXGI_GAMMA_CONTROL_CAPABILITIES;
using Rgb = ::DXGI_RGB;
inline constexpr ::DXGI_FEATURE FEATURE_PRESENT_ALLOW_TEARING = ::DXGI_FEATURE_PRESENT_ALLOW_TEARING;
} // namespace gvk
