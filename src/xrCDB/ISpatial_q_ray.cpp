#include "stdafx.h"
#include "ISpatial.h"
#include "ray_box.h"

extern Fvector c_spatial_offset[8];

namespace Spatial
{
template <bool b_first, bool b_nearest>
class ray_walker
{
    RayBox box;
    Fvector pos;
    Fvector dir;
    u32 mask;
    float range;
    xr_vector<ISpatial*>* q_out;

    // A node's box is twice its cell: an object lies in the cell its centre is in and may reach out of it.
    ICF bool _box(const Fvector& n_C, const float n_R, float& dist) const
    {
        const __m128 center = _mm_setr_ps(n_C.x, n_C.y, n_C.z, 0.f);
        const __m128 extents = _mm_set1_ps(n_R + n_R);
        return box.hit(_mm_sub_ps(center, extents), _mm_add_ps(center, extents), dist);
    }

public:
    ray_walker(xr_vector<ISpatial*>* _result, u32 _mask, const Fvector& _start, const Fvector& _dir, float _range)
        : box(_start, _dir), pos(_start), dir(_dir), mask(_mask), range(_range), q_out(_result)
    {
    }

    void walk(ISpatial_NODE* N, const Fvector& n_C, float n_R)
    {
        float d;
        if (!_box(n_C, n_R, d) || d > range)
            return;

        for (auto& it : N->items)
        {
            ISpatial* S = it;
            if (mask != (S->GetSpatialData().type & mask))
                continue;
            Fsphere& sS = S->GetSpatialData().sphere;
            int quantity;
            float afT[2];
            Fsphere::ERP_Result result = sS.intersect(pos, dir, range, quantity, afT);

            if (result == Fsphere::rpOriginInside || ((result == Fsphere::rpOriginOutside) && (afT[0] < range)))
            {
                if constexpr (b_nearest)
                {
                    switch (result)
                    {
                    case Fsphere::rpOriginInside: range = afT[0] < range ? afT[0] : range; break;
                    case Fsphere::rpOriginOutside: range = afT[0]; break;
                    }
                }
                q_out->push_back(S);
                if constexpr (b_first)
                    return;
            }
        }

        // recurse
        float c_R = n_R / 2;
        for (u32 octant = 0; octant < 8; octant++)
        {
            if (!N->children[octant])
                continue;
            Fvector c_C;
            c_C.mad(n_C, c_spatial_offset[octant], c_R);
            walk(N->children[octant], c_C, c_R);
            if constexpr (b_first)
            {
                if (!q_out->empty())
                    return;
            }
        }
    }
};
} // namespace Spatial

void ISpatial_DB::q_ray(
    xr_vector<ISpatial*>& R, u32 _o, u32 _mask_and, const Fvector& _start, const Fvector& _dir, float _range)
{
    using namespace Spatial;

    std::shared_lock scope(cs);
    R.clear();
    const auto walk = [&]<bool first, bool nearest>() {
        ray_walker<first, nearest>(&R, _mask_and, _start, _dir, _range).walk(m_root, m_center, m_bounds);
    };
    switch (_o & (O_ONLYFIRST | O_ONLYNEAREST))
    {
    case O_ONLYFIRST | O_ONLYNEAREST: walk.template operator()<true, true>(); break;
    case O_ONLYFIRST: walk.template operator()<true, false>(); break;
    case O_ONLYNEAREST: walk.template operator()<false, true>(); break;
    default: walk.template operator()<false, false>(); break;
    }
}
