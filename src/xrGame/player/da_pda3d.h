// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// The PDA whose screen is on a device in the player's hands (docs/dead-air/PDA_3D.md): the window of the PDA drawn into a
// texture, and what its screen looks like. Whoever wants the PDA opens and closes the window; the hands follow it by
// themselves (player/PdaInHands.h). The data is dead_air_x64_pda3d.ltx.
namespace da_pda3d
{
// The device can be shown: the settings name its section, the section its look in the hands, and the model is there.
// Without it the PDA is a window of the game's interface.
bool available();
// The section of the device.
const shared_str& animator_section();

// The window on the screen of the device. It opens only where the player sees his own hands; everywhere else false: the
// PDA is a window of the interface then as well.
bool show_window();
void hide_window();
bool window_shown();
// What a key of the PDA does: opens it, lowers it from the face, or closes it. False: the window of the interface is asked
// for, or is open.
bool toggle();

// The device is in the hands.
void set_presenter_active(bool active);
bool presenter_active();
// The device is at the face and its window has the cursor; the player still walks.
void take_cursor();
void give_cursor();
bool ui_focused();
// The window asks to be lowered from the face.
void request_unzoom();
bool consume_unzoom_request();

// The window is drawn into its texture in this frame.
bool want_rt();
// How much of the way to a dark glass the interference has gone, 0 to 1. No charge is the whole of it.
float torn();
// The glass shows nothing.
bool dark();
// Of the screen, once a frame.
void update();
// The device begins to rise: by the marks of its motion the screen lights up and starts. Milliseconds of the game's clock.
void on_shown(u32 motion_start_ms, u32 motion_end_ms);
// Another player, another life.
void reset();

// The cursor pushes the stick of the device: what it did since the last step is one of eight ways, a click or nothing.
void joystick_accum(float dx, float dy);
void joystick_click();
// True when the stick stands otherwise than before.
bool joystick_step();
const char* joystick_suffix();
}

// Console: 1 - the window is drawn into its texture whatever happens, 2 - and the texture over the picture.
extern int g_pda3d_dbg;
