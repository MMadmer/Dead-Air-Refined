#include "stdafx.h"

#include "xrCDB.h"

#include <limits>

namespace CDB
{
namespace
{
ICF __m128 load(const Fvector& v) { return _mm_setr_ps(v.x, v.y, v.z, 0.f); }

ICF __m128 yzx(__m128 v) { return _mm_shuffle_ps(v, v, _MM_SHUFFLE(3, 0, 2, 1)); }
ICF __m128 zxy(__m128 v) { return _mm_shuffle_ps(v, v, _MM_SHUFFLE(3, 1, 0, 2)); }
ICF __m128 absolute(__m128 v) { return _mm_andnot_ps(_mm_set1_ps(-0.f), v); }
ICF __m128 cross(__m128 a, __m128 b) { return _mm_sub_ps(_mm_mul_ps(yzx(a), zxy(b)), _mm_mul_ps(zxy(a), yzx(b))); }

ICF float dot(__m128 a, __m128 b)
{
    const __m128 m = _mm_mul_ps(a, b);
    return _mm_cvtss_f32(_mm_add_ss(_mm_add_ss(m, _mm_shuffle_ps(m, m, _MM_SHUFFLE(1, 1, 1, 1))), _mm_movehl_ps(m, m)));
}

ICF bool any(__m128 mask) { return (_mm_movemask_ps(mask) & 7) != 0; }

template <bool bClass3, bool bFirst>
class box_collider
{
    COLLIDER& dest;
    const TRI* const tris;
    const Fvector* const verts;

    const __m128 center, extents;
    __m128 lo[3], hi[3];

    // Whether an axis square to an edge and to a side of the box parts the two. `a` and `b` are the ends of the triangle
    // on such an axis: the ends of the edge itself lie on one point of it.
    ICF bool parted(__m128 edge, __m128 a, __m128 b) const
    {
        const __m128 pa = cross(a, edge), pb = cross(b, edge);
        const __m128 along = absolute(edge);
        const __m128 reach = _mm_add_ps(_mm_mul_ps(zxy(along), yzx(extents)), _mm_mul_ps(yzx(along), zxy(extents)));
        return any(_mm_or_ps(_mm_cmpgt_ps(_mm_min_ps(pa, pb), reach),
            _mm_cmplt_ps(_mm_max_ps(pa, pb), _mm_sub_ps(_mm_setzero_ps(), reach))));
    }

    ICF bool overlaps(const TRI& T) const
    {
        const __m128 v0 = _mm_sub_ps(load(verts[T.verts[0]]), center);
        const __m128 v1 = _mm_sub_ps(load(verts[T.verts[1]]), center);
        const __m128 v2 = _mm_sub_ps(load(verts[T.verts[2]]), center);

        // The triangle's own box.
        if (any(_mm_or_ps(_mm_cmpgt_ps(_mm_min_ps(_mm_min_ps(v0, v1), v2), extents),
                _mm_cmplt_ps(_mm_max_ps(_mm_max_ps(v0, v1), v2), _mm_sub_ps(_mm_setzero_ps(), extents)))))
            return false;

        // Its plane.
        const __m128 e0 = _mm_sub_ps(v1, v0), e1 = _mm_sub_ps(v2, v1);
        const __m128 normal = cross(e0, e1);
        if (std::abs(dot(normal, v0)) > dot(absolute(normal), extents))
            return false;

        if constexpr (bClass3)
        {
            if (parted(e0, v0, v2) || parted(e1, v0, v2) || parted(_mm_sub_ps(v0, v2), v0, v1))
                return false;
        }
        return true;
    }

public:
    box_collider(COLLIDER& dest, const Fvector* verts, const TRI* tris, const Fvector& c, const Fvector& e)
        : dest(dest), tris(tris), verts(verts), center(load(c)), extents(load(e))
    {
        for (int axis = 0; axis < 3; ++axis)
        {
            lo[axis] = _mm_set1_ps(c[axis] - e[axis]);
            hi[axis] = _mm_set1_ps(c[axis] + e[axis]);
        }
    }

    ICF u32 meets(const Node& node) const
    {
        const Node::Boxes boxes = node.boxes();
        const auto within = [&](int axis) {
            const __m128 origin = _mm_set1_ps(node.origin[axis]), step = _mm_set1_ps(node.step[axis]);
            return _mm_and_ps(_mm_cmple_ps(_mm_add_ps(origin, _mm_mul_ps(boxes.lo[axis], step)), hi[axis]),
                _mm_cmpge_ps(_mm_add_ps(origin, _mm_mul_ps(boxes.hi[axis], step)), lo[axis]));
        };
        return node.branches(_mm_and_ps(_mm_and_ps(within(0), within(1)), within(2)));
    }

    ICF bool done() const { return bFirst && dest.r_count(); }

    ICF void triangle(u32 number)
    {
        const TRI& T = tris[number];
        if (!overlaps(T))
            return;
        RESULT& R = dest.r_add();
        R.id = int(number);
        R.verts[0] = verts[T.verts[0]];
        R.verts[1] = verts[T.verts[1]];
        R.verts[2] = verts[T.verts[2]];
        R.dummy = T.dummy;
    }
};
} // namespace

void COLLIDER::box_query(u32 box_mode, const MODEL* model, const Fvector& center, const Fvector& extents)
{
    r_clear();
    if (model->terrain)
    {
        // (The tree after it: "only first" is any one of both.)
        vox_box_query(
            model->terrain, &center.x, &extents.x,
            [](void* ctx, const vox_hit* hits, uint32_t count) {
                COLLIDER& dest = *static_cast<COLLIDER*>(ctx);
                for (u32 i = 0; i < count; ++i)
                {
                    RESULT& r = dest.r_add();
                    for (int k = 0; k < 3; ++k)
                        r.verts[k].set(hits[i].v[k][0], hits[i].v[k][1], hits[i].v[k][2]);
                    r.dummy = hits[i].dummy;
                    r.id = int(hits[i].id);
                }
            },
            this);
        if (box_mode & OPT_ONLYFIRST && r_count())
        {
            rd.resize(1);
            return;
        }
    }
    const Node* nodes = model->tree.root();
    if (!nodes)
        return;

    const auto run = [&]<bool Class3, bool First>() {
        box_collider<Class3, First> collider(*this, model->verts, model->tris, center, extents);
        walk(nodes, collider);
    };
    if (box_mode & OPT_FULL_TEST)
        box_mode & OPT_ONLYFIRST ? run.operator()<true, true>() : run.operator()<true, false>();
    else
        box_mode & OPT_ONLYFIRST ? run.operator()<false, true>() : run.operator()<false, false>();
}
} // namespace CDB
