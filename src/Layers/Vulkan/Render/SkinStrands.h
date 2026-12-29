// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "SkinCut.h"

namespace xray::render
{
// The fingers that one bone moves together. The mesh tells them apart: past the knuckles nothing holds one to another.
class SkinStrands
{
public:
    // `corners` are the faces of the whole model, three vertices each.
    SkinStrands(std::span<const SkinCut::Bone> skeleton, u16 bone, std::span<const SkinVertex> corners);

    u32 count() const { return u32(m_roots.size()); } // none when the bone moves a single thing
    const Fvector& root(u32 strand) const { return m_roots[strand]; } // where it leaves the knuckle, in the bind pose
    u32 of(const Fvector& place) const;
    // `visit(strand, place)` for every place of the mesh there is on them.
    template <typename Visit>
    void each_place(const Visit& visit) const
    {
        for (const Point& point : m_points)
            visit(point.strand, point.place);
    }
    const xr_vector<u16>& branch() const { return m_branch; } // the bone and those below it, a parent before its children

private:
    struct Point
    {
        Fvector place;
        u32 strand;
    };

    xr_vector<u16> m_branch;
    xr_vector<Point> m_points;
    xr_vector<Fvector> m_roots;
};

// While a mesh is cut the strands have bones of their own, after those of the skeleton: the branch of their bone once for
// each of them.
class StrandBones
{
public:
    StrandBones(const SkinStrands& strands, xr_vector<SkinCut::Bone>& skeleton);

    BoneSet of(u32 strand) const;
    void take(std::span<SkinVertex> vertices) const;
    void give_back(std::span<SkinVertex> vertices) const;

private:
    const SkinStrands& m_strands;
    u16 m_first;
};
} // namespace xray::render
