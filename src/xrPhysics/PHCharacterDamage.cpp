// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "PHCharacterDamage.h"
#include "DamageSource.h"
#include "IPhysicsShellHolder.h"
#include "PHWorld.h"
#include "params.h"

void CPHCharacterDamage::Clear()
{
    Reinit();
    m_type = ALife::eHitTypeStrike;
}

void CPHCharacterDamage::Reinit()
{
    m_object = u16(-1);
    m_callback = nullptr;
    m_speed = 0.f;
    m_initiated = false;
}

void CPHCharacterDamage::Take(float speed, const Blow& blow)
{
    if (speed <= m_speed)
        return;
    m_speed = speed;
    m_point = blow.point;
    m_direction = blow.normal;
    m_object = blow.holder ? blow.holder->ObjectID() : u16(-1);
    m_callback = blow.holder ? blow.holder->ObjectGetCollisionHitCallback() : nullptr;
}

void CPHCharacterDamage::TakeStanding(const Blow& blow)
{
    // The speed into the surface alone: what goes along it is friction, and a fall that brushes a wall is no landing.
    if (blow.material && !blow.material->Flags.test(SGameMtl::flPassable))
        Take(_abs(blow.own) * blow.material->fBounceDamageFactor, blow);
}

void CPHCharacterDamage::TakeMoving(const Blow& blow)
{
    if (!blow.material || blow.own > blow.other || !blow.holder || blow.holder->ObjectGetDestroy() ||
        blow.holder->ObjectBumpsLightly())
        return;
    // What the two lose if they go on together, each loss by the share that harms.
    const float both = blow.own_mass + blow.other_mass;
    const float carried = blow.own * blow.own_mass + blow.other * blow.other_mass;
    const float energy = blow.own * blow.own * blow.own_mass / 2.f * own_factor +
        blow.other * blow.other * blow.other_mass / 2.f * object_damage_factor - carried * carried / both / 2.f;
    if (energy > 0.f)
        Take(_sqrt(energy / blow.own_mass * 2.f) * blow.material->fBounceDamageFactor, blow);
}

u16 CPHCharacterDamage::DamageInitiatorID() const
{
    if (m_object != u16(-1))
    {
        IGameObject* const found = ph_world->Objects().Find(m_object);
        IPhysicsShellHolder* const holder = found ? ph_world->Objects().Holder(*found) : nullptr;
        if (holder && !holder->ObjectGetDestroy())
            if (IDamageSource* const source = holder->ObjectCastIDamageSource())
                if (const u16 initiator = source->Initiator(); initiator != u16(-1))
                    return initiator;
    }
    return m_holder->ObjectID();
}

IGameObject* CPHCharacterDamage::DamageInitiator() const
{
    VERIFY(m_holder);
    if (m_object != u16(-1))
        if (const u16 initiator = DamageInitiatorID(); initiator != m_holder->ObjectID())
            return ph_world->Objects().Find(initiator);
    return m_holder->IObject();
}
