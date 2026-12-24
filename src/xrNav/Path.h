// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a creature goes by, whatever it goes over: points, each with its own "up". And how a body follows them: nothing
// here knows how the path was found or what moves the body.
#pragma once

#include "Common/world/MotionTarget.h"

#include <span>

namespace Nav
{
struct PathPoint
{
    Fvector position;
    u32 vertex_id; // the node of level.ai under it
    u32 velocity; // which of the creature's speeds it is gone at
    Fvector up{0.f, 1.f, 0.f};
    Locomotion mode{Locomotion::Walk}; // how it is come to

    void set_position(const Fvector& value) { position = value; }
    void set_vertex_id(const u32 value) { vertex_id = value; }
    Fvector& get_position() { return position; }
    u32 get_vertex_id() const { return vertex_id; }
};

// A place on a surface and what is up there.
struct SurfacePlace
{
    Fvector position;
    Fvector up{0.f, 1.f, 0.f};
};

using PathView = std::span<const PathPoint>;

// A part of a step that bends at the points of the path: the straight piece it ends on.
struct Step
{
    Fvector position; // where that piece begins
    Fvector direction; // from there to the next point, not a unit
    float length; // of it
    float rest; // how much of the step is left there; none past the end of the path

    Fvector motion() const { return length > 0.f ? Fvector().mul(direction, rest / length) : Fvector{}; }
};

// A body at `from` goes `distance` along a path of two points at least. `point` is the last one it has passed and is
// moved on: over the points the body stands beyond, then over those the step passes.
Step advance(PathView path, const Fvector& from, u32& point, float distance);

// Where the step leads, by the point it ends on.
MotionTarget target_of(const Step& step, PathView path, u32 point, float speed);

// The "up" of a body at a place between `point` and the next one.
Fvector up_at(PathView path, u32 point, const Fvector& place);

// Where a body that keeps to the path will be; `from` lies between `point` and the next one.
Fvector ahead(PathView path, const Fvector& from, u32& point, float distance);

// The way left from a point of the path to its end.
float length_from(PathView path, u32 point);
} // namespace Nav
