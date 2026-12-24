// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// The engine's splash: the Grizzly emblem (tools/branding/grizzly_emblem.py) in neon lines on black, drawn on the CPU at
// the window's own resolution, so it is sharp on any screen. The neon lights up stroke by stroke, catches with a flicker
// and then breathes. It opens before the game's renderer and needs no graphics device: on Windows the frames go to the
// window through GDI, whichever renderer the player chose; elsewhere the finished frame is drawn once by the same
// formula.

// Opens the window and draws in it on a thread of its own until the splash is hidden.
void grizzly_splash_show(bool topmost);
// Nothing when there is none.
void grizzly_splash_hide();
