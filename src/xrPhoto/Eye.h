// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/_matrix.h"
#include "xrCore/_vector2.h"

namespace photo
{
// Where the camera is and how it looks. Angles in radians, as Fmatrix::setHPB has them; the field of view in degrees, down the
// picture.
struct Eye
{
    Fvector place{};
    float heading{}, pitch{}, roll{};
    float fov{60.f};

    [[nodiscard]] Fmatrix Frame() const;
    // The way to a point of the picture, which is `wide` times as wide as it is high.
    [[nodiscard]] Fvector Ray(const Fvector2& at, float wide) const;
};

// What the hands ask of the camera in this frame.
struct Hands
{
    Fvector way{}; // right, up, forward: -1 to 1 each
    Fvector2 turn{}; // of a stick, right and up: -1 to 1
    Fvector2 drag{}; // of a mouse, right and up: radians through the usual lens
    float roll{}; // -1 to 1, to the right
    bool fast{};
};

// The part of the way that keeps its end within `reach` of the middle: at the edge the camera slides along it.
[[nodiscard]] Fvector within_reach(const Fvector& from, const Fvector& way, const Fvector& middle, float reach);

// The camera in flight: it gathers its pace and stops softly, and turns as slowly as its lens is long.
class Flight
{
public:
    // How far it wants to go in this time, metres; its eye has been turned.
    [[nodiscard]] Fvector Fly(Eye& eye, const Hands& hands, float speed, float seconds);
    void Stop();

private:
    Fvector m_pace{}; // metres a second
    Fvector2 m_turn{};
    float m_roll{};
};
} // namespace photo
