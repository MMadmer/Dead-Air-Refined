#include "stdafx.h"

#include "xrCDB.h"
#include "Frustum.h"

namespace CDB
{
namespace
{
template <bool bClass3, bool bFirst>
class frustum_collider
{
    COLLIDER& dest;
    const TRI* const tris;
    const Fvector* const verts;
    const CFrustum& frustum;

    void triangle(u32 number)
    {
        const TRI& T = tris[number];
        if constexpr (bClass3)
        {
            sPoly src, dst;
            src.resize(3);
            src[0] = verts[T.verts[0]];
            src[1] = verts[T.verts[1]];
            src[2] = verts[T.verts[2]];
            if (!frustum.ClipPoly(src, dst))
                return;
        }
        RESULT& R = dest.r_add();
        R.id = int(number);
        R.verts[0] = verts[T.verts[0]];
        R.verts[1] = verts[T.verts[1]];
        R.verts[2] = verts[T.verts[2]];
        R.dummy = T.dummy;
    }

public:
    frustum_collider(COLLIDER& dest, const Fvector* verts, const TRI* tris, const CFrustum& frustum)
        : dest(dest), tris(tris), verts(verts), frustum(frustum)
    {
    }

    // `mask`: the planes the box above still crosses.
    void walk(const Node* nodes, const Node& node, u32 mask)
    {
        for (u32 i = 0; i < 4 && node.branch[i] != Node::none; ++i)
        {
            Fvector box[2];
            for (int axis = 0; axis < 3; ++axis)
            {
                box[0][axis] = node.origin[axis] + float(node.lo[axis][i]) * node.step[axis];
                box[1][axis] = node.origin[axis] + float(node.hi[axis][i]) * node.step[axis];
            }
            u32 crossed = mask;
            if (frustum.testAABB(&box[0].x, crossed) == fcvNone)
                continue;
            if (node.branch[i] & 1)
                triangle(node.branch[i] >> 1);
            else
                walk(nodes, nodes[node.branch[i] >> 1], crossed);
            if (bFirst && dest.r_count())
                return;
        }
    }
};
} // namespace

void COLLIDER::frustum_query(u32 frustum_mode, const MODEL* model, const CFrustum& frustum)
{
    r_clear();
    // (The model's own triangles alone: no frustum is asked of a level's collision.)
    const Node* nodes = model->tree.root();
    if (!nodes)
        return;

    const auto run = [&]<bool Class3, bool First>() {
        frustum_collider<Class3, First>(*this, model->verts, model->tris, frustum).walk(nodes, nodes[0], frustum.getMask());
    };
    if (frustum_mode & OPT_FULL_TEST)
        frustum_mode & OPT_ONLYFIRST ? run.operator()<true, true>() : run.operator()<true, false>();
    else
        frustum_mode & OPT_ONLYFIRST ? run.operator()<false, true>() : run.operator()<false, false>();
}
} // namespace CDB
