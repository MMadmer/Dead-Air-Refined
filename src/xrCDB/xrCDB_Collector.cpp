#include "stdafx.h"

#include "xrCDB.h"

namespace CDB
{
u32 Collector::VPack(const Fvector& V, float eps)
{
    for (auto I = verts.begin(); I != verts.end(); ++I)
        if (I->similar(V, eps))
            return u32(I - verts.begin());

    verts.emplace_back(V);
    return u32(verts.size() - 1);
}

void Collector::add_face_packed_D(const Fvector& v0, const Fvector& v1, const Fvector& v2, // vertices
    u32 dummy, float eps)
{
    TRI T;
    T.verts[0] = VPack(v0, eps);
    T.verts[1] = VPack(v1, eps);
    T.verts[2] = VPack(v2, eps);
    T.dummy = dummy;
    faces.emplace_back(std::move(T));
}
} // namespace CDB
