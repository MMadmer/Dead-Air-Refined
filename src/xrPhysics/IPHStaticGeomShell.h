#pragma once
#include "PhysicsExternalCommon.h"

class XR_NOVTABLE IPHStaticGeomShell
{
protected:
    virtual ~IPHStaticGeomShell() = 0;

};

inline IPHStaticGeomShell::~IPHStaticGeomShell() = default;

class IPhysicsShellHolder;
class IClimableObject;
IPHStaticGeomShell* P_BuildStaticGeomShell(
    IPhysicsShellHolder* obj, ObjectContactCallbackFun* object_contact_callback);
IPHStaticGeomShell* P_BuildLeaderGeomShell(
    IClimableObject* obj, ObjectContactCallbackFun* callback, const Fobb& b);
void DestroyStaticGeomShell(IPHStaticGeomShell*& p);
