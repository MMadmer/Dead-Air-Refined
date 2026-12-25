// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

namespace XMS
{
struct Module;
struct ScreenDecl;
} // namespace XMS

// The level a main menu screen stands on (MODDING.md, "A level under the main menu"): the world the renderer
// draws under the screen's layers, dressed with what the screen's module stands on it (overlay.things), seen
// from one of its cameras, at the screen's time of day and in its weather. No game: no objects, no player, no
// physics, no input of its own. It lives while the main menu is open with that screen and is gone before a
// game's level loads.
namespace XmsMenuWorld
{
// The screen's level, asked for: loaded by the menu's next frame under the loading screen, unless it is the one up
// already. False: none will be drawn.
bool Show(const XMS::Module& module, const XMS::ScreenDecl& screen);
// The menu's frame: a world asked for is loaded here, outside the menu's activation.
void Pump();
void Hide();
// Before a disconnect deletes every effect the game plays: the world's are given back, and played again.
void OnDisconnect();
// A world is up: the menu draws the scene under itself.
bool Shown();
// A world is up or asked for: the menu keeps the clock running.
bool Wanted();
// xms_level_dress, xms_screens: what stands where and where the camera is
void Describe();
} // namespace XmsMenuWorld
