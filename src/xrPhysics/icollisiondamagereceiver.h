#pragma once
#include "PhysicsExternalCommon.h"

class XR_NOVTABLE ICollisionDamageReceiver
{
public:
    virtual void CollisionHit(u16 source_id, u16 bone_id, float power, const Fvector& dir, Fvector& pos) = 0;

protected:
    virtual ~ICollisionDamageReceiver() = 0;
};

inline ICollisionDamageReceiver::~ICollisionDamageReceiver() = default;

void DamageReceiverCollisionCallback(bool& do_collide, SPHContact& contact);
void BreakableObjectCollisionCallback(bool& do_collide, SPHContact& contact);
