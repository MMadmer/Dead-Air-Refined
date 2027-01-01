// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/_vector2.h"
#include "xrCore/xr_types.h"

namespace photo
{
// The lens, the light and the film of the photo mode (docs/dead-air/PHOTO_MODE.md): the session writes it, the renderer draws
// the frame by it (da_photo.h). While it is off it changes nothing, whatever stands here.
struct Look
{
    enum class Film : u32
    {
        Usual,
        Mono,
        Sepia,
        Faded,
        Silver, // dark and dry, little colour
        Cold,
        Slide, // bright and full of colour
        Count
    };

    // How high the picture stands on the film, metres: that of a medium format camera, for a shallow focus to show.
    static constexpr float FilmHeight = 0.06f;
    // The widest circle a point out of focus makes: of the picture's height, its radius.
    static constexpr float WidestCircle = 0.045f;

    bool on{};

    float aperture{}; // the number f is divided by; 0: everything is sharp
    float focus{}; // metres; 0: what lies at focus_at is sharp
    Fvector2 focus_at{0.5f, 0.5f}; // of the picture
    u32 blades{}; // of the diaphragm: the corners of a light out of focus; 0: it is round
    float fringes{}; // 0 to 1: how far the colours part at the edges

    float exposure{}; // stops
    float contrast{}, highlights{}, shadows{}; // -1 to 1, and so the three below
    float saturation{}, warmth{}, tint{};
    float bloom{1.f}; // times what the game draws
    float vignette{}, grain{}; // 0 to 1
    Film film{};
    float film_share{1.f};

    float fog{1.f}; // times the distance the haze begins and ends at
    float aspect{}; // the width of the picture to its height; 0: the screen's
    bool fine{}; // the frame is the picture itself: the lens takes its time

    // What the circle of a point out of focus grows by: its radius, of the picture's height, is this times
    // |distance - focus| / (distance * (focus - focal length)).
    [[nodiscard]] float CircleScale(float fov_degrees) const;
    // Of the lens with this field of view down the picture, metres.
    [[nodiscard]] static float FocalLength(float fov_degrees);

    // Of the eye that gets used to the light: it goes on while the photo mode holds the world still.
    [[nodiscard]] float Seconds(float of_world, float of_clock) const { return on ? of_clock : of_world; }
};

extern Look g_look;
} // namespace photo
