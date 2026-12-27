// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "Layers/Vulkan/Platform/LoadingWindow.h"

// The library of the windows serves the main thread alone: the game draws its loading screens itself, between its steps.
namespace Platform
{
struct LoadingWindow::State {};

LoadingWindow::LoadingWindow() = default;
LoadingWindow::~LoadingWindow() = default;
bool LoadingWindow::make() { return false; }
void LoadingWindow::destroy() {}
WindowSize LoadingWindow::find_game(void*) { return {}; }
void LoadingWindow::cover_game(void*) {}
bool LoadingWindow::visible() const { return false; }
void LoadingWindow::hide() {}
bool LoadingWindow::show(const void*, WindowSize) { return false; }
void LoadingWindow::answer() {}
std::string LoadingWindow::cursor() const { return {}; }
} // namespace Platform
