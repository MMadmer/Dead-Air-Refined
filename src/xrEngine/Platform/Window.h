// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/xr_types.h"

#include <string>

struct SDL_Window;

// What the engine asks of the system about its windows beyond SDL.
namespace Platform
{
// The window as the system knows it, what Vulkan and the system's own calls take. (Linux, where it depends on the
// display server: SDL's window itself.)
[[nodiscard]] void* system_window(SDL_Window* window);
// What SDL has to know of a window at its birth for Vulkan to draw into it, as flags of SDL.
[[nodiscard]] u64 drawn_window() noexcept;

// Before the first window: the system never covers one of ours with a frozen picture of it, though a long step of a loading
// keeps its thread from answering while another one draws.
void keep_windows_live();

// A window belongs to a thread. From another one a call of SDL that changes it may wait for that thread, which may be waiting
// for the very thread that calls: from there the window is only asked, with no wait.
enum class WindowChange : u8
{
    minimize,
    restore,
    hide,
};
[[nodiscard]] bool on_window_thread(SDL_Window* window);
void ask_window(SDL_Window* window, WindowChange change);

void keep_off_taskbar(SDL_Window* window);
void show_unfocused(SDL_Window* window);

// The cursor over the windows of the calling thread, whichever is set there: over a window whose thread answers nothing for
// seconds, as in a loading, the system may set the arrow by itself.
void show_cursor(bool show);

// The graphics cards of this computer as the system names them, UTF-8, separated by a comma; empty when it says none.
[[nodiscard]] std::string graphics_cards();
// A note over everything else, in UTF-8; returns when it was read.
void show_note(pcstr title, pcstr text);
} // namespace Platform
