// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How much of the light gets through what stands in its way: 0 for none of it. From any thread.
#pragma once

class IGameObject;

namespace Perception
{
float material_transparency(u32 material);

// Of a part of an object that a ray met, `through` telling it of a material. What has no bones hides nothing.
float part_transparency(IGameObject& object, u32 element, float (*through)(u32 material));

// Of what a ray met in the game: a part of an object, or without one a triangle of the level.
float transparency(IGameObject* object, u32 element);
} // namespace Perception
