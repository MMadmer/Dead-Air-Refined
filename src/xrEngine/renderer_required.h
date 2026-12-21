// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// The start cannot go on without the renderer: a window in the language of the system says why, and the process ends.

// The graphics card does not run Vulkan 1.3, or the driver failed to give the game a device on it. `details` are the
// renderer's own words for the log and the window.
[[noreturn]] ENGINE_API void renderer_vulkan_required(pcstr details);
// A file of the renderer is missing or cannot be read.
[[noreturn]] ENGINE_API void renderer_files_damaged(pcstr details);
