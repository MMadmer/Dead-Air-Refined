// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "Layers/Vulkan/Platform/Surface.h"

#include "xrCore/Platform/Thread.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>

#include <algorithm>
#include <chrono>

namespace Platform
{
namespace
{
SDL_Window* of(void* window) { return static_cast<SDL_Window*>(window); }
} // namespace

std::span<const pcstr> surface_extensions()
{
    u32 count{};
    const pcstr* names = SDL_Vulkan_GetInstanceExtensions(&count);
    return { names, names ? count : 0 };
}

// The player asks for the capture himself here (OBS_VKCAPTURE).
void leave_idle_capture_out() {}

pcstr vulkan_library() { return "libvulkan.so.1"; }

pcstr surface_call() { return nullptr; }

VkResult make_surface(const VkInstance instance, PFN_vkVoidFunction, void* window, VkSurfaceKHR& surface)
{
    return SDL_Vulkan_CreateSurface(of(window), instance, nullptr, &surface) ? VK_SUCCESS : VK_ERROR_INITIALIZATION_FAILED;
}

WindowSize window_size(void* window)
{
    int width{}, height{};
    SDL_GetWindowSizeInPixels(of(window), &width, &height);
    return { u32(std::max(1, width)), u32(std::max(1, height)) };
}

void resize_window(void* window, const WindowSize size)
{
    const WindowSize now = window_size(window);
    if (now.width == size.width && now.height == size.height)
        return;
    // The window's size is in points, and there may be more than a pixel in one.
    const float pixels = std::max(SDL_GetWindowPixelDensity(of(window)), 1.f);
    SDL_SetWindowSize(of(window), int(float(size.width) / pixels + 0.5f), int(float(size.height) / pixels + 0.5f));
}

bool window_minimized(void* window) { return SDL_GetWindowFlags(of(window)) & SDL_WINDOW_MINIMIZED; }

// No thread asks another one's windows for anything here.
void answer_windows() { sleep_finely(std::chrono::milliseconds(1)); }
} // namespace Platform
