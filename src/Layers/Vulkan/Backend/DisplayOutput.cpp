// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "DisplayOutput.h"

#include <SDL3/SDL_properties.h>
#include <SDL3/SDL_video.h>

namespace xray::render::display_output
{
namespace
{
// scRGB's 1.0, the unit the system states the white of an SDR picture in.
constexpr float kScRgbNits = 80.f;
// BT.2408's reference white and a common panel, for a display that states nothing.
constexpr float kReferenceWhiteNits = 203.f;
constexpr float kCommonPeakNits = 1000.f;

constexpr float kLeastPaperNits = 80.f;
constexpr float kMostPaperNits = 500.f;
constexpr float kMostPeakNits = 10000.f;

// The slope of the film curve's light at a toned 1, where the highlights begin (DA_DISPLAY_JOIN of da_display.h).
constexpr float kJoinSlope = 0.3585f;
} // namespace

Display Read(SDL_Window* window)
{
    const SDL_PropertiesID properties = SDL_GetWindowProperties(window);
    Display display;
    display.hdr = SDL_GetBooleanProperty(properties, SDL_PROP_WINDOW_HDR_ENABLED_BOOLEAN, false);
    const float white = SDL_GetFloatProperty(properties, SDL_PROP_WINDOW_SDR_WHITE_LEVEL_FLOAT, 0.f) * kScRgbNits;
    const float headroom = SDL_GetFloatProperty(properties, SDL_PROP_WINDOW_HDR_HEADROOM_FLOAT, 0.f);
    display.white_nits = white > 0.f ? white : kReferenceWhiteNits;
    display.peak_nits = headroom > 1.f ? display.white_nits * headroom : kCommonPeakNits;
    if (const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window)))
        display.refresh_rate = mode->refresh_rate;
    return display;
}

Kind Choose(Kind wanted, const Display& display, bool dlss_frames)
{
    if (!display.hdr)
        return Kind::SDR;
    return wanted == Kind::ScRGB && dlss_frames ? Kind::HDR10 : wanted;
}

Levels ChooseLevels(float paper_nits, float peak_nits, const Display& display)
{
    Levels levels;
    levels.paper_nits = clampr(paper_nits > 0.f ? paper_nits : display.white_nits, kLeastPaperNits, kMostPaperNits);
    levels.peak_nits = clampr(peak_nits > 0.f ? peak_nits : display.peak_nits, levels.paper_nits, kMostPeakNits);
    return levels;
}

float WhiteTone(Kind kind, const Levels& levels)
{
    if (kind == Kind::SDR)
        return 1.f;
    return 1.f + 0.5f * (levels.peak_nits / levels.paper_nits - 1.f) / kJoinSlope;
}

gvk::Format ChainFormat(Kind kind)
{
    switch (kind)
    {
    case Kind::HDR10: return gvk::FORMAT_R10G10B10A2_UNORM;
    case Kind::ScRGB: return gvk::FORMAT_R16G16B16A16_FLOAT;
    default: return gvk::FORMAT_R8G8B8A8_UNORM;
    }
}

pcstr Name(Kind kind)
{
    switch (kind)
    {
    case Kind::HDR10: return "HDR10";
    case Kind::ScRGB: return "scRGB";
    default: return "sRGB";
    }
}
} // namespace xray::render::display_output
