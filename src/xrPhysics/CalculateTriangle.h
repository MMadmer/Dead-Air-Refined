#pragma once

#include "MathUtils.h"

#include "tri-colliderknoopc/dTriColliderMath.h"

#include "ode_redefine.h"
#include "xrCDB/xr_area.h"

#pragma warning(push)
#pragma warning(disable : 4995)
#pragma warning(disable : 4267)
ICF void CalculateInitTriangle(CDB::TRI* XTri, Triangle& triangle, const Fvector* V_array)
{
    const float* VRT[3] = {
        (dReal*)&V_array[XTri->verts[0]], (dReal*)&V_array[XTri->verts[1]], (dReal*)&V_array[XTri->verts[2]]};
    dVectorSub(triangle.side0, VRT[1], VRT[0]);
    dVectorSub(triangle.side1, VRT[2], VRT[1]);
    triangle.T = XTri;
    dCROSS(triangle.norm, =, triangle.side0, triangle.side1);
    cast_fv(triangle.norm).normalize();
    triangle.pos = dDOT(VRT[0], triangle.norm);
}
#pragma warning(pop)
