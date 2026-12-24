// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "Layers/Vulkan/Platform/TaskbarPreview.h"

// The desktops keep the last picture of a minimized window themselves, and ask the program for none.
namespace Platform
{
struct TaskbarPreview::State {};

TaskbarPreview::TaskbarPreview() = default;
TaskbarPreview::~TaskbarPreview() = default;
void TaskbarPreview::attach(void*, void (*)(u32)) {}
void TaskbarPreview::detach() {}
bool TaskbarPreview::minimized() const { return false; }
void TaskbarPreview::enable(bool) {}
bool TaskbarPreview::wanted() const { return false; }
u32* TaskbarPreview::picture(WindowSize) { return nullptr; }
void TaskbarPreview::drop_picture() {}
void TaskbarPreview::show() {}
} // namespace Platform
