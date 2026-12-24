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

void DamageReceiverCollisionCallback(const SPHContactEvent& contact);
void BreakableObjectCollisionCallback(const SPHContactEvent& contact);
