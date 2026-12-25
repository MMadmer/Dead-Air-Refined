#include "stdafx.h"
#include "xrCDB/Intersect.hpp"
#include "Layers/Vulkan/Render/du_cone.h"

namespace xray::render
{

bool CRenderTarget::enable_scissor(light* L) // true if intersects near plane
{

    // Near plane intersection
    bool near_intersect = false;
    {
        Fmatrix& M = Device.mFullTransform;
        Fvector4 plane;
        plane.x = -(M._14_ + M.i.z);
        plane.y = -(M._24_ + M.j.z);
        plane.z = -(M._34_ + M.k.z);
        plane.w = -(M._44_ + M.c.z);
        float denom = -1.0f / _sqrt(_sqr(plane.x) + _sqr(plane.y) + _sqr(plane.z));
        plane.mul(denom);
        Fplane P;
        P.n.set(plane.x, plane.y, plane.z);
        P.d = plane.w;
        float p_dist = P.classify(L->spatial.sphere.P) - L->spatial.sphere.R;
        near_intersect = (p_dist <= 0);
    }

    return near_intersect;
}
} // namespace xray::render
