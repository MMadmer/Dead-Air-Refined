// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "Surface.h"

#include "Common/Noncopyable.hpp"

#include <memory>

namespace Platform
{
// The picture the taskbar shows of a minimized window whose game goes on: the system asks for one while the player looks.
class TaskbarPreview final : Noncopyable
{
public:
    TaskbarPreview();
    ~TaskbarPreview();

    // `heard` is told of every message of the window. One window at a time.
    void attach(void* window, void (*heard)(u32 message));
    void detach();
    // Whether there is a window whose preview the game draws, and it is minimized.
    [[nodiscard]] bool minimized() const;

    void enable(bool on);
    // The system asked for a picture a moment ago.
    [[nodiscard]] bool wanted() const;

    // The memory of a picture of that size, B in the lowest byte, the top row first; null when there is none to be had.
    [[nodiscard]] u32* picture(WindowSize size);
    void drop_picture();
    // The picture changed.
    void show();

private:
    struct State;
    std::unique_ptr<State> m_state;
};
} // namespace Platform
