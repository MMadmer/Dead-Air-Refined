// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/xr_types.h"

#ifndef VK_NO_PROTOTYPES
#define VK_NO_PROTOTYPES
#endif
#include <vulkan/vulkan.h>

#include <span>

// The window as the renderer has it: what Platform::system_window (xrEngine/Platform/Window.h) answers for the game's.
namespace Platform
{
// What the instance has to be made with for a window to be drawn into. Asked once the window is there.
[[nodiscard]] std::span<const pcstr> surface_extensions();

// Asked once, before Vulkan's library is loaded. The capture layer of OBS, once installed, loads itself into every program that
// draws with Vulkan: it is left out while OBS itself is not running, of the instances NVIDIA's libraries make too.
void leave_idle_capture_out();

// Vulkan's own library, by the name the system has it under.
[[nodiscard]] pcstr vulkan_library();

// The Vulkan call that makes a window's surface, for an SDK that has one of its own in its place; null where the library of
// the windows makes the surface.
[[nodiscard]] pcstr surface_call();
[[nodiscard]] VkResult make_surface(VkInstance instance, PFN_vkVoidFunction call, void* window, VkSurfaceKHR& surface);

// The part of the window that is drawn into, in pixels.
struct WindowSize
{
    u32 width{}, height{};
};
[[nodiscard]] WindowSize window_size(void* window);
void resize_window(void* window, WindowSize size);
[[nodiscard]] bool window_minimized(void* window);

// Waits a millisecond at the most, and answers what other threads ask of this one's windows meanwhile.
void answer_windows();
} // namespace Platform
