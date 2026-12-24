// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "SolverJolt.h"

#include "xrPhysics/CollideClasses.h"

#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseLayer.h>
#include <Jolt/Physics/Collision/ObjectLayer.h>

namespace Solver
{
// The layer of a body is its classes and, above them, its group: the rule of the classes reads both off it. The level
// is the bit between the two.
constexpr JPH::ObjectLayer level_layer = 1u << collide_class_count;

constexpr JPH::ObjectLayer layer_of(CLClassBits classes, CGID group)
{
    return (classes & (level_layer - 1)) | JPH::ObjectLayer(group) << (collide_class_count + 1);
}
constexpr CLClassBits classes_of(JPH::ObjectLayer layer) { return layer & (level_layer - 1); }
constexpr CGID group_of(JPH::ObjectLayer layer) { return CGID(layer >> (collide_class_count + 1)); }

constexpr bool layers_collide(JPH::ObjectLayer layer1, JPH::ObjectLayer layer2)
{
    if (layer1 == level_layer || layer2 == level_layer)
        return layer1 != layer2 && classes_collide_level(classes_of(layer1 == level_layer ? layer2 : layer1));
    return classes_collide(classes_of(layer1), group_of(layer1), classes_of(layer2), group_of(layer2));
}

// Two trees of bodies: the level, which never moves, and everything else.
constexpr JPH::BroadPhaseLayer level_tree{0};
constexpr JPH::BroadPhaseLayer body_tree{1};

class Trees final : public JPH::BroadPhaseLayerInterface
{
public:
    JPH::uint GetNumBroadPhaseLayers() const override { return 2; }
    JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer layer) const override
    {
        return layer == level_layer ? level_tree : body_tree;
    }
};

class LayerMeetsTree final : public JPH::ObjectVsBroadPhaseLayerFilter
{
public:
    bool ShouldCollide(JPH::ObjectLayer layer, JPH::BroadPhaseLayer tree) const override
    {
        return tree != level_tree || layers_collide(layer, level_layer);
    }
};

class LayersMeet final : public JPH::ObjectLayerPairFilter
{
public:
    bool ShouldCollide(JPH::ObjectLayer layer1, JPH::ObjectLayer layer2) const override { return layers_collide(layer1, layer2); }
};
} // namespace Solver
