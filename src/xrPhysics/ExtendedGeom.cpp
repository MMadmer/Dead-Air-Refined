#include "StdAfx.h"
#include "ExtendedGeom.h"
#include "dcylinder/dCylinder.h"
bool IsCyliderContact(const dContact& c)
{
    int geomClass = -1;
    if (dGeomGetBody(c.geom.g1))
    {
        geomClass = dGeomGetClass(retrieveGeom(c.geom.g1));
    }
    else
    {
        geomClass = dGeomGetClass(retrieveGeom(c.geom.g2));
    }

    return (geomClass == dCylinderClassUser);
}
