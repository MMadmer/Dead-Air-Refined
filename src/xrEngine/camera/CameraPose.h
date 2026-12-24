// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/_matrix.h"
#include "xrCore/_quaternion.h"
#include "xrEngine/device.h"

// A step from one frame to another, told inside the first one: where to and by what turn. The turn is a rotation vector:
// the axis, as long as the angle.
struct CameraOffset
{
    Fvector move{ 0.f, 0.f, 0.f };
    Fvector turn{ 0.f, 0.f, 0.f };
};

// Where a view stands, how it is turned and what it sees. The turn is free: up is where the view's own up is, and what the
// world calls up is said apart, for the few things that go along it.
struct CameraPose
{
    Fvector position{ 0.f, 0.f, 0.f };
    Fquaternion rotation{ 0.f, 0.f, 0.f, 1.f };
    // The up of the body the view belongs to: a step, a landing and a crouch move the view along it.
    Fvector vertical{ 0.f, 1.f, 0.f };
    float fov{ 90.f }; // degrees, across the picture
    float aspect{ 1.f }; // the picture's height to its width
    float near_plane{ VIEWPORT_NEAR };
    float far_plane{ 100.f };

    // Right, up, forward and the position.
    Fmatrix matrix() const;
    Fvector right() const;
    Fvector up() const;
    Fvector forward() const;

    // `up` need not be square to `forward`.
    void look(const Fvector& forward, const Fvector& up);
    // Takes the place and the turn of a matrix without a scale.
    void place(const Fmatrix& frame);

    void lift(float height) { position.mad(vertical, height); }
    // In the view's own frame. The angles are those of Fmatrix::setHPB.
    void turn(const Fquaternion& local);
    void turn(float heading, float pitch, float bank);
    // Goes the way of a frame that is told inside this one; `share` of it.
    void step(const Fmatrix& local, float share = 1.f);
    void step(const CameraOffset& offset, float share = 1.f);
    // Moves with a thing that went from one pose to another, as if it were fixed to that thing.
    void carry(const CameraPose& from, const CameraPose& to);
    // `share` of the way to another pose; the shorter turn.
    void approach(const CameraPose& target, float share);
};

// The step that leads from a pose to another one.
CameraOffset offset_between(const CameraPose& from, const CameraPose& to);
