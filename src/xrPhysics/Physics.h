#pragma once

#include "dcylinder/dCylinder.h"
#include "PhysicsShell.h"
#include "PHObject.h"
#include "PHInterpolation.h"
#include "xrCore/_cylinder.h"
#include "PhysicsCommon.h"
#include "PHWorld.h"
#include "PHContactBodyEffector.h"
#include "phvalide.h"
///////////////////////////////////////////////////////////////////////////////

void BodyCutForce(dBodyID body, float l_limit, float w_limit);

extern CPHContactBodyEffectors ContactEffectors;
// Forgets the contacts of the pass and what they do to the bodies.
void EndContactsPass();
void NearCallback(CPHObject* obj1, CPHObject* obj2, dGeomID o1, dGeomID o2);
void CollideStatic(dGeomID o2, CPHObject* obj2);

extern dJointGroupID ContactGroup;
extern Fbox phBoundaries;

IC bool PhOutOfBoundaries(const Fvector& v) { return v.y < phBoundaries.y1; }
