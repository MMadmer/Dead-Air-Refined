// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The skin of a body cut where a limb has come off, and the flesh that closes the cut. It is geometry alone, in the bind
// pose of the model: what hangs more on the bones that are gone than on those that are left goes with them, and the
// triangles between the two are cut along a ragged line.
#pragma once

#include "SkinSlices.h"
#include "SkinVertex.h"
#include "xrCore/BoneSet.h"

#include <span>

namespace xray::render
{
struct SkinMesh
{
    xr_vector<SkinVertex> vertices;
    xr_vector<u16> indices;
};

class SkinCut
{
public:
    struct Bone
    {
        u16 parent; // none for the first one
        Fvector place; // in the bind pose of the model
        const SkinSlice* slice{}; // of the limb that begins with it; a bone in the middle of the whole texture without one
    };

    // The model looks to the front in its bind pose.
    SkinCut(std::span<const Bone> skeleton, const BoneSet& gone, const Fvector& front = {0.f, 0.f, 1.f});

    // What is left of a mesh.
    SkinMesh cut(std::span<const SkinVertex> vertices, std::span<const u16> indices);
    // What closes the holes in all the meshes cut so far.
    SkinMesh flesh() const;

private:
    struct Joint
    {
        u16 bone; // the first of those behind the joint
        u16 holds; // what is left next to it
        Fvector place;
        Fvector out; // from what is left to what is gone
        const SkinSlice* slice;
    };
    // Of the cut, one triangle wide, as what is left of the triangle goes round.
    struct Edge
    {
        SkinVertex from, to;
        u16 joint;
    };
    struct Links;

    u16 joint(u16 bone, u16 holds, bool behind_is_gone, std::span<const Bone> skeleton);
    float share_of(const SkinVertex& vertex) const;
    float ragged_by(std::span<const SkinVertex> vertices, std::span<const u16> indices) const;
    u16 joint_of(const SkinVertex& vertex) const;
    SkinVertex held(const SkinVertex& vertex) const;
    SkinVertex between(const SkinVertex& a, const SkinVertex& b, float share) const;
    // The directions of its picture on a cut that looks out there: to the top of it and to the outer side of the limb.
    std::pair<Fvector, Fvector> lies(const Joint& joint, const Fvector& out) const;
    void close(u16 joint, SkinMesh& flesh) const;

    BoneSet m_gone;
    Fvector m_front;
    xr_vector<u16> m_holds; // of every bone the one that is left and takes its vertices, itself when it is left
    xr_vector<u16> m_joint_of; // of every bone that is gone
    xr_vector<Joint> m_joints;
    xr_vector<Edge> m_edges;
    float m_facing{}; // above zero when the corners of a face go round its normal the right-handed way
};
} // namespace xray::render
