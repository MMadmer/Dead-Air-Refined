#include "stdafx.h"
#include "xrCDB/Intersect.hpp"
#include "Layers/Vulkan/Render/du_cone.h"

namespace xray::render::RENDER_NAMESPACE
{

bool tri_vs_sphere_intersect(Fvector& SC, float R, Fvector& v0, Fvector& v1, Fvector& v2)
{
    Fvector e0, e1;
    return CDB::TestSphereTri(SC, R, v0, e0.sub(v1, v0), e1.sub(v2, v0));
}

void CRenderTarget::enable_dbt_bounds(light* L)
{
    if (!RImplementation.o.nvdbt)
        return;
    if (!ps_r2_ls_flags.test(R2FLAG_USE_NVDBT))
        return;

    u32 mask = 0xffffffff;
    EFC_Visible vis = RImplementation.ViewBase.testSphere(L->spatial.sphere.P, L->spatial.sphere.R * 1.01f, mask);
    if (vis != fcvFully)
        return;

    // xform BB
    Fbox BB;
    Fvector rr;
    rr.set(L->spatial.sphere.R, L->spatial.sphere.R, L->spatial.sphere.R);
    BB.setb(L->spatial.sphere.P, rr);

    Fbox bbp;
    bbp.invalidate();
    for (u32 i = 0; i < 8; i++)
    {
        Fvector pt;
        BB.getpoint(i, pt);
        Device.mFullTransform.transform(pt);
        bbp.modify(pt);
    }
    u_DBT_enable(bbp.vMin.z, bbp.vMax.z);
}

// nv-DBT
bool CRenderTarget::u_DBT_enable(float /*zMin*/, float /*zMax*/) { return false; }
void CRenderTarget::u_DBT_disable() { }

bool CRenderTarget::enable_scissor(light* L) // true if intersects near plane
{

    // Near plane intersection
    bool near_intersect = false;
    {
        Fmatrix& M = Device.mFullTransform;
        Fvector4 plane;
        plane.x = -(M._14 + M._13);
        plane.y = -(M._24 + M._23);
        plane.z = -(M._34 + M._33);
        plane.w = -(M._44 + M._43);
        float denom = -1.0f / _sqrt(_sqr(plane.x) + _sqr(plane.y) + _sqr(plane.z));
        plane.mul(denom);
        Fplane P;
        P.n.set(plane.x, plane.y, plane.z);
        P.d = plane.w;
        float p_dist = P.classify(L->spatial.sphere.P) - L->spatial.sphere.R;
        near_intersect = (p_dist <= 0);
    }
#ifdef DEBUG
    if (true)
    {
        Fsphere S;
        S.set(L->spatial.sphere.P, L->spatial.sphere.R);
        dbg_spheres.emplace_back(S, L->color);
    }
#endif

    // Scissor
    //. disable scissor because some bugs prevent it to work through multi-portals
    //. if (!HW.Caps.bScissor)	return		near_intersect;
    return near_intersect;

}
} // namespace xray::render::RENDER_NAMESPACE
