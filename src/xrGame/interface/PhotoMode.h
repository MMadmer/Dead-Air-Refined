// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/xr_types.h"

namespace photo
{
class Session;
}

// The photo mode in the game (docs/dead-air/PHOTO_MODE.md): when it opens and closes, its window, and the devices that fly its
// camera. What it does is the session's (xrPhoto/Session.h).
namespace PhotoMode
{
// False: there is nothing to photograph now, or something else has the screen.
bool Open();
// At the next frame: whoever asks may be its own window.
void Close();
// At once: the level or its interface goes.
void Drop();

// Null while it is closed.
[[nodiscard]] photo::Session* Session();
[[nodiscard]] inline bool Opened() { return Session() != nullptr; }

[[nodiscard]] bool PanelShown();
void ShowPanel(bool shown);

// Once a frame, after the player's camera.
void Run();

// A button that goes down: both sticks of the gamepad pressed together open the mode. True: the press is taken.
bool OpensBy(int key);
// The mouse turns the camera and the wheel its lens; false: they are the window's.
bool Turn(float dx, float dy);
bool Zoom(float steps);
} // namespace PhotoMode
