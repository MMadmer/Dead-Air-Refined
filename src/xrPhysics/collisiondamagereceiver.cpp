#include "StdAfx.h"

#include "icollisiondamagereceiver.h"
#include "IPhysicsShellHolder.h"

void DamageReceiverCollisionCallback(bool& /**do_collide**/, SPHContact& contact)
{
    const SGameMtl* own = contact.own.material;
    const SGameMtl* damager = contact.other.material;
    if (own->Flags.test(SGameMtl::flPassable) || damager->Flags.test(SGameMtl::flPassable))
        return;
    if (!contact.own.holder)
        return;
    ICollisionDamageReceiver* dr = contact.own.holder->ObjectPhCollisionDamageReceiver();
    if (!dr)
        return;

    float damager_factor = damager->fBounceDamageFactor;
    if (contact.other.character)
        contact.other.holder->BonceDamagerCallback(damager_factor);

    const float factors = own->fBounceDamageFactor + damager_factor;
    if (fis_zero(factors))
        return;

    // It is not the position in the bone's space.
    Fvector pos = Fvector().sub(contact.point, contact.OwnPosition());
    dr->CollisionHit(contact.other.holder ? contact.other.holder->ObjectID() : u16(-1), contact.own.bone,
        contact.Energy() * damager_factor / factors, contact.normal, pos);
}

void BreakableObjectCollisionCallback(bool& /**do_collide**/, SPHContact& contact)
{
    VERIFY(contact.own.holder);
    ICollisionDamageReceiver* dr = contact.own.holder->ObjectPhCollisionDamageReceiver();
    VERIFY(dr);
    Fvector pos = contact.point;
    dr->CollisionHit(u16(-1), u16(-1), contact.OtherEnergy(), contact.normal, pos);
}
