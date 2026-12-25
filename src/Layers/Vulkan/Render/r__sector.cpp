// Portal.cpp: implementation of the CPortal class.
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "r__sector.h"
#include "Common/LevelStructure.hpp"
#include "xrEngine/xr_object.h"
#include "FBasicVisual.h"
#include "xrEngine/IGame_Persistent.h"

namespace xray::render
{
//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////
CPortal::CPortal()
{
}

CPortal::~CPortal()
{
}

//
void CPortal::setup(const level_portal_data_t& data, const xr_vector<CSector*>& sectors)
{
    const auto* V = data.vertices.cbegin();
    const auto vcnt = data.vertices.size();
    CSector* face = sectors[data.sector_front];
    CSector* back = sectors[data.sector_back];

    // calc sphere
    Fbox BB;
    BB.invalidate();
    for (u32 v = 0; v < vcnt; v++)
        BB.modify(V[v]);
    BB.getsphere(S.P, S.R);

    //
    poly.assign(V, vcnt);
    pFace = face;
    pBack = back;
    std::fill(std::begin(fade_marker), std::end(fade_marker), 0xffffffff);

    Fvector N, T;
    N.set(0, 0, 0);

    u32 _cnt = 0;
    for (u32 i = 2; i < vcnt; i++)
    {
        T.mknormal_non_normalized(poly[0], poly[i - 1], poly[i]);
        float m = T.magnitude();
        if (m > EPS_S)
        {
            N.add(T.div(m));
            _cnt++;
        }
    }
    R_ASSERT2(_cnt, "Invalid portal detected");
    N.div(float(_cnt));
    P.build(poly[0], N);

}

void CSector::setup(const level_sector_data_t& data, const xr_vector<CPortal*> &portals)
{
    // Assign portal polygons
    const auto num_portals = data.portals_id.size();
    m_portals.resize(num_portals);
    for (u32 idx = 0; idx < num_portals; ++idx)
    {
        const auto ID = data.portals_id[idx];
        m_portals[idx] = portals[ID];
    }

    // Assign visual
    m_root = static_cast<dxRender_Visual*>(RImplementation.getVisual(data.root_id));
}
} // namespace xray::render
