#include "StdAfx.h"
#include "PHMoveStorage.h"

void CPHPositionsPairs::Positions(Fvector& p0, Fvector& p1)
{
    CODEGeom* g = *geom;
    p0.set(cast_fv(dGeomGetUserData(g->geometry_bt())->last_pos));
    if (g->is_transformed_bt())
        g->get_global_center_bt(p1);
    else
        p1.set(cast_fv(dGeomGetPosition(g->geometry_transform())));
}
