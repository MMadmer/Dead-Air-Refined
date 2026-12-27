// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "Surface.h"

#include "Common/Noncopyable.hpp"

#include <memory>
#include <string>

namespace Platform
{
// A window right over the game's that belongs to the thread which made it: it is drawn into while the game's own thread
// answers nothing. All calls are that thread's.
class LoadingWindow final : Noncopyable
{
public:
    LoadingWindow();
    ~LoadingWindow();

    // False where the system lets no other thread have a window.
    [[nodiscard]] bool make();
    void destroy();

    // Where the game's window is on the screen now; nothing while it is minimized or hidden.
    [[nodiscard]] WindowSize find_game(void* game);
    // Puts the window there, over the game's and no higher, so another program the player went to stays over both.
    void cover_game(void* game);
    [[nodiscard]] bool visible() const;
    void hide();

    // width x height pixels, B in the lowest byte, the top row first. (The window is not seen before its first picture.)
    bool show(const void* pixels, WindowSize size);
    // Takes what the system has for the window.
    void answer();
    // What shows a cursor over the window all the same, for the log; empty: nothing does.
    [[nodiscard]] std::string cursor() const;

private:
    struct State;
    std::unique_ptr<State> m_state;
};
} // namespace Platform
