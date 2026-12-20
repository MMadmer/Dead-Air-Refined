// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The loading screen's presenter through Vulkan (xrEngine/da_loading_presenter.h): a thread and a window of
// its own, frames drawn on the renderer's device and given to the window through GDI (one device and one swap chain in
// the process: an overlay hooks the presents, a driver's low latency mode takes one chain), a video taken from the
// Media Foundation media engine in system memory with its sound, a mod's shader compiled to SPIR-V by the shader
// library. The Vulkan renderer registers it when its mode is set up (xrRender_R6.cpp).
#pragma once

class DaLoadingBackend;

namespace gvk
{
DaLoadingBackend* MakeLoadingBackend();
} // namespace gvk
