// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the display is given: sRGB codes, HDR10 or scRGB, and in the last two the brightness of the picture's white and
// of its brightest light (docs/dead-air/OUTPUT_TRANSFORM.md, section 4). CHW chooses the output when it makes the swap
// chain and at every reset.
#pragma once

#include "Layers/Vulkan/Core/gvk_types.h"

struct SDL_Window;

namespace xray::render::display_output
{
enum class Kind : u32 // the values of r__hdr_output
{
    SDR,
    HDR10,
    ScRGB,
};

// What the display the window is on says of itself.
struct Display
{
    bool hdr{}; // it is in its HDR mode
    float white_nits{}; // what the desktop shows the white of an SDR picture at
    float peak_nits{};
    float refresh_rate{}; // of its mode, in hertz; 0: unknown
};

struct Levels
{
    float paper_nits{}; // 1.0 of the picture and of the interface
    float peak_nits{};
};

Display Read(SDL_Window* window);

// DLSS frame generation takes HDR10 and no scRGB.
Kind Choose(Kind wanted, const Display& display, bool dlss_frames);
// 0 for a level the player left to the display.
Levels ChooseLevels(float paper_nits, float peak_nits, const Display& display);

// The toned luminance at which a highlight has turned white (da_tone.h): 1 is where an SDR picture ends, and an HDR one
// has turned white half way to the display's peak.
float WhiteTone(Kind kind, const Levels& levels);

gvk::Format ChainFormat(Kind kind);
pcstr Name(Kind kind);
} // namespace xray::render::display_output
