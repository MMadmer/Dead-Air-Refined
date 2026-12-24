#pragma once
#include "PhysicsExternalCommon.h"

class XR_NOVTABLE IPHStaticGeomShell
{
public:
    virtual ~IPHStaticGeomShell() = 0;
};

inline IPHStaticGeomShell::~IPHStaticGeomShell() = default;

class IPhysicsShellHolder;
class IClimableObject;
// The box of the object's model stands where the object does until it is destroyed; the listener hears of what meets
// it, and the holder is notified after that. The model keeps its pose meanwhile.
IPHStaticGeomShell* P_BuildStaticGeomShell(IPhysicsShellHolder* obj, ContactEventFun* listener);
IPHStaticGeomShell* P_BuildLeaderGeomShell(
    IClimableObject& ladder, IPhysicsShellHolder& holder, ObjectContactCallbackFun* callback, const Fobb& b);
void DestroyStaticGeomShell(IPHStaticGeomShell*& p);
