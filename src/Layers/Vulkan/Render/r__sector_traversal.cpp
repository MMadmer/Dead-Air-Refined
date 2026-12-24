#include "stdafx.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/Environment.h"
#include "FVF.h"

namespace xray::render
{
CPortalTraverser::CPortalTraverser() { i_marker = 0xffffffff; }

void CPortalTraverser::traverse(IRender_Sector* start, CFrustum& F, Fvector& vBase, Fmatrix& mXFORM, u32 options, u32 context_id)
{
    VERIFY(context_id < R__NUM_CONTEXTS);
    i_context = context_id;

    if (options & VQ_FADE)
    {
        f_portals.clear();
        f_portals.reserve(16);
    }

    VERIFY(start);
    i_marker++;
    i_options = options;
    i_vBase = vBase;
    i_mXFORM = mXFORM;
    i_start = (CSector*)start;
    r_sectors.clear();
    i_near = VIEWPORT_NEAR + EPS_L;
    traverse_sector(i_start, F);
}

void CPortalTraverser::fade_portal(CPortal* _p, float ssa)
{
    // Several ways may lead to one portal, it fades once.
    if (std::exchange(_p->fade_marker[i_context], i_marker) != i_marker)
        f_portals.emplace_back(_p, ssa);
}

// A frustum built from a portal the eye stands in is degenerate.
bool CPortalTraverser::is_near(const CPortal& portal) const
{
    return _abs(portal.P.classify(i_vBase)) <= i_near &&
        i_vBase.distance_to_sqr(portal.S.P) <= _sqr(portal.S.R + i_near);
}
extern float r_ssaDISCARD;
extern float r_ssaLOD_A, r_ssaLOD_B;
void CPortalTraverser::fade_render()
{
    if (f_portals.empty())
        return;

    // re-sort, back to front
    std::sort(f_portals.begin(), f_portals.end(), [this](const auto& p1, const auto& p2)
    {
        const float d1 = i_vBase.distance_to_sqr(p1.first->S.P);
        const float d2 = i_vBase.distance_to_sqr(p2.first->S.P);
        return d2 > d1; // descending, back to front
    });

    // calc poly-count
    u32 _pcount = 0;
    for (u32 _it = 0; _it < f_portals.size(); _it++)
        _pcount += f_portals[_it].first->getPoly().size() - 2;

    // fill buffers
    u32 _offset = 0;
    FVF::L* _v = (FVF::L*)RImplementation.Vertex.Lock(_pcount * 3, RImplementation.m_PortalFadeGeom.stride(), _offset);
    float ssaRange = r_ssaLOD_A - r_ssaLOD_B;
    Fvector _ambient_f = env::frame().weather.ambient;
    u32 _ambient = color_rgba_f(_ambient_f.x, _ambient_f.y, _ambient_f.z, 0);
    for (u32 _it = 0; _it < f_portals.size(); _it++)
    {
        std::pair<CPortal*, float>& fp = f_portals[_it];
        CPortal* portal = fp.first;
        float _ssa = fp.second;
        float ssaDiff = _ssa - r_ssaLOD_B;
        float ssaScale = ssaDiff / ssaRange;
        int iA = iFloor((1 - ssaScale) * 255.5f);
        clamp(iA, 0, 255);
        u32 _clr = subst_alpha(_ambient, u32(iA));

        // fill polys
        u32 _polys = portal->getPoly().size() - 2;
        for (u32 _pit = 0; _pit < _polys; _pit++)
        {
            _v->set(portal->getPoly()[0], _clr);
            _v++;
            _v->set(portal->getPoly()[_pit + 1], _clr);
            _v++;
            _v->set(portal->getPoly()[_pit + 2], _clr);
            _v++;
        }
    }
    RImplementation.Vertex.Unlock(_pcount * 3, RImplementation.m_PortalFadeGeom.stride());

    // render
    RCache.set_xform_world(Fidentity);
    RCache.set_Shader(RImplementation.m_PortalFadeShader);
    RCache.set_Geometry(RImplementation.m_PortalFadeGeom);
    RCache.set_CullMode(CULL_NONE);
    RCache.Render(gvk::PT_TRIANGLELIST, _offset, _pcount);
    RCache.set_CullMode(CULL_CCW);

    // cleanup
    f_portals.clear();
}

void CPortalTraverser::traverse_sector(CSector* sector, CFrustum& F)
{
    // Register traversal process sector
    if (sector->r_marker[i_context] != i_marker)
    {
        sector->r_marker[i_context] = i_marker;
        r_sectors.push_back(sector);
        sector->r_frustums[i_context].clear();
    }
    sector->r_frustums[i_context].push_back(F);

    // Search visible portals and go through them
    sPoly S, D;
    for (u32 I = 0; I < sector->m_portals.size(); I++)
    {
        CPortal* PORTAL = sector->m_portals[I];

        // A sector seen through two openings needs the frustum of either. One way never crosses a portal twice, and
        // the number of ways through it is limited: a dense graph of portals has too many.
        CPortal::Walk& walk = PORTAL->walk[i_context];
        if (walk.marker != i_marker)
            walk = {i_marker};
        if (walk.on_path || walk.visits >= CPortal::MaxVisits)
            continue;

        // The start is seen whole already.
        const bool near_portal = is_near(*PORTAL);
        CSector* pSector = near_portal ? PORTAL->getSector(sector) : PORTAL->getSectorBack(i_vBase);
        if (!pSector || pSector == sector || pSector == i_start)
            continue;

        // Early-out sphere
        if (!F.testSphere_dirty(PORTAL->S.P, PORTAL->S.R))
            continue;

        if (near_portal)
        {
            ++walk.visits;
            walk.on_path = true;
            traverse_sector(pSector, F);
            walk.on_path = false;
            continue;
        }

        // SSA  (if required)
        if (i_options & CPortalTraverser::VQ_SSA)
        {
            Fvector dir2portal;
            dir2portal.sub(PORTAL->S.P, i_vBase);
            const float radius = PORTAL->S.R;
            const float distSQ = dir2portal.square_magnitude();
            const float ssaUpperBound = radius * radius / distSQ;
            if (ssaUpperBound < r_ssaDISCARD)
                continue;

            dir2portal.div(_sqrt(distSQ));
            const float ssa = ssaUpperBound * _abs(PORTAL->P.n.dotproduct(dir2portal));
            if (ssa < r_ssaDISCARD)
                continue;

            if (i_options & CPortalTraverser::VQ_FADE)
            {
                if (ssa < r_ssaLOD_A)
                    fade_portal(PORTAL, ssa);
                if (ssa < r_ssaLOD_B)
                    continue;
            }
        }

        // Clip by frustum
        CPortal::Poly& POLY = PORTAL->getPoly();
        S.assign(&*POLY.begin(), POLY.size());
        D.clear();
        sPoly* P = F.ClipPoly(S, D);
        if (!P)
            continue;

        if ((i_options & CPortalTraverser::VQ_HOM) && !RImplementation.HOM.visible_opening(*P))
            continue;

        // Create _new_ frustum and recurse
        CFrustum Clip;
        Clip.CreateFromPortal(P, PORTAL->P.n, i_vBase, i_mXFORM);
        ++walk.visits;
        walk.on_path = true;
        traverse_sector(pSector, Clip);
        walk.on_path = false;
    }
}
} // namespace xray::render
