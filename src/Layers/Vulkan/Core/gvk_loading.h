// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The loading screen's presenter through Vulkan (xrEngine/da_loading_presenter.h): a thread, a window and a swap chain
// of its own on the renderer's device (one device in the process: an overlay hooks its presents), a video taken from
// the Media Foundation media engine in system memory with its sound, a mod's shader compiled to SPIR-V by the shader
// library. The Vulkan renderer registers it when its mode is set up (xrRender_R6.cpp).
#pragma once

class DaLoadingBackend;

namespace gvk
{
DaLoadingBackend* MakeLoadingBackend();
} // namespace gvk
