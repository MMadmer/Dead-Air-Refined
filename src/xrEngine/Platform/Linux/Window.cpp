// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "xrEngine/Platform/Window.h"

#include <SDL3/SDL.h>

#include <filesystem>
#include <fstream>

namespace Platform
{
namespace
{
// The name the list of the devices of PCI has for the two numbers (four hexadecimal digits each), or the numbers themselves.
std::string device_name(const std::string& vendor, const std::string& device)
{
    for (const pcstr list : {"/usr/share/hwdata/pci.ids", "/usr/share/misc/pci.ids"})
    {
        std::ifstream names(list);
        std::string line, maker;
        while (std::getline(names, line))
        {
            if (line.empty() || line[0] == '#')
                continue;
            if (line[0] != '\t')
            {
                if (!maker.empty())
                    return maker + ' ' + vendor + ':' + device;
                if (line.starts_with(vendor + "  "))
                    maker = line.substr(vendor.size() + 2);
            }
            else if (!maker.empty() && line.starts_with('\t' + device + "  "))
                return maker + ' ' + line.substr(device.size() + 3);
        }
    }
    return vendor + ':' + device;
}

std::string number_in(const std::filesystem::path& file)
{
    std::string number;
    std::ifstream(file) >> number;
    return number.starts_with("0x") ? number.substr(2) : number;
}
} // namespace

void* system_window(SDL_Window* window) { return window; }
u64 drawn_window() noexcept { return SDL_WINDOW_VULKAN; }

void keep_windows_live() {}

bool on_window_thread(SDL_Window* window) { return !window || SDL_IsMainThread(); }

void ask_window(SDL_Window* window, const WindowChange change)
{
    const auto run = [](auto call, SDL_Window* target) { SDL_RunOnMainThread(call, target, false); };
    switch (change)
    {
    case WindowChange::minimize: run([](void* target) { SDL_MinimizeWindow(static_cast<SDL_Window*>(target)); }, window); break;
    case WindowChange::restore: run([](void* target) { SDL_RestoreWindow(static_cast<SDL_Window*>(target)); }, window); break;
    case WindowChange::hide: run([](void* target) { SDL_HideWindow(static_cast<SDL_Window*>(target)); }, window); break;
    }
}

// (A window whose parent is known is no window of its own to the desktops.)
void keep_off_taskbar(SDL_Window*) {}

// (SDL hides it itself.)
void show_cursor(bool) {}

void show_unfocused(SDL_Window* window)
{
    SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN, "0");
    SDL_ShowWindow(window);
    SDL_ResetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN);
}

std::string graphics_cards()
{
    std::string cards;
    std::error_code failure;
    for (const auto& entry : std::filesystem::directory_iterator("/sys/class/drm", failure))
    {
        // (A card is cardN; cardN-DP-1 is one of its sockets.)
        const std::string name = entry.path().filename();
        if (!name.starts_with("card") || name.contains('-'))
            continue;
        const std::string vendor = number_in(entry.path() / "device/vendor"), device = number_in(entry.path() / "device/device");
        if (vendor.empty() || device.empty())
            continue;
        if (!cards.empty())
            cards += ", ";
        cards += device_name(vendor, device);
    }
    return cards;
}

void show_note(const pcstr title, const pcstr text) { SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title, text, nullptr); }
} // namespace Platform
