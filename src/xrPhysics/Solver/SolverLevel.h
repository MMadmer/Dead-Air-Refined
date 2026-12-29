// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "SolverJolt.h"

#include <Jolt/Physics/Collision/Shape/Shape.h>

namespace CDB
{
class MODEL;
}

namespace Solver
{
// The level as one shape. It holds no triangle: every question goes to the static collision, the voxel terrain in it
// included. A triangle is solid on the side it is seen from. Its number is the sub-shape, its material the user data of
// the sub-shape. A triangle bodies pass through is met by a body that touches it, so that water and bushes are known,
// and by no ray and no body on its way, unless the way is asked about by the rules of a body (GroundFilter), which may
// hold it. Who asks what a shape touches may leave out triangles by a filter.
class LevelShape final : public JPH::Shape
{
public:
    static constexpr JPH::EShapeSubType sub_type = JPH::EShapeSubType::User1;

    explicit LevelShape(const CDB::MODEL& level);

    // Once the shapes of the library are registered.
    static void register_type();
    // The number the static collision gives the triangle.
    static u32 triangle_of(const JPH::SubShapeID& id);

    const CDB::MODEL& level() const { return m_level; }
    // How far a point is over the plane of the triangle.
    float over(const JPH::SubShapeID& triangle, JPH::Vec3Arg point) const;

    bool MustBeStatic() const override { return true; }
    JPH::AABox GetLocalBounds() const override;
    JPH::uint GetSubShapeIDBitsRecursive() const override;
    float GetInnerRadius() const override { return 0.f; }
    JPH::MassProperties GetMassProperties() const override { return {}; }
    const JPH::PhysicsMaterial* GetMaterial(const JPH::SubShapeID& triangle) const override;
    JPH::uint64 GetSubShapeUserData(const JPH::SubShapeID& triangle) const override;
    JPH::Vec3 GetSurfaceNormal(const JPH::SubShapeID& triangle, JPH::Vec3Arg position) const override;
    void GetSupportingFace(const JPH::SubShapeID& triangle, JPH::Vec3Arg direction, JPH::Vec3Arg scale, JPH::Mat44Arg place,
        SupportingFace& face) const override;
    bool CastRay(const JPH::RayCast& ray, const JPH::SubShapeIDCreator& id, JPH::RayCastResult& hit) const override;
    void CastRay(const JPH::RayCast& ray, const JPH::RayCastSettings& settings, const JPH::SubShapeIDCreator& id,
        JPH::CastRayCollector& collector, const JPH::ShapeFilter& filter) const override;
    Stats GetStats() const override;
    float GetVolume() const override { return 0.f; }

    // A surface without a volume holds no point and sinks nowhere; soft bodies and lists of triangles are used by nobody.
    void CollidePoint(
        JPH::Vec3Arg, const JPH::SubShapeIDCreator&, JPH::CollidePointCollector&, const JPH::ShapeFilter&) const override
    {
    }
    void GetSubmergedVolume(
        JPH::Mat44Arg, JPH::Vec3Arg, const JPH::Plane&, float& total, float& submerged, JPH::Vec3& center) const override;
    void CollideSoftBodyVertices(
        JPH::Mat44Arg, JPH::Vec3Arg, const JPH::CollideSoftBodyVertexIterator&, JPH::uint, int) const override
    {
    }
    void GetTrianglesStart(GetTrianglesContext&, const JPH::AABox&, JPH::Vec3Arg, JPH::QuatArg, JPH::Vec3Arg) const override {}
    int GetTrianglesNext(GetTrianglesContext&, int, JPH::Float3*, const JPH::PhysicsMaterial**) const override { return 0; }

private:
    const CDB::MODEL& m_level;
};
} // namespace Solver
