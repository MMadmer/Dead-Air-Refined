#pragma once

#include "object/damage_manager.h"
#include "base/hit_immunity.h"
#include "object/PHCollisionDamageReceiver.h"
#include "object/PHDestroyable.h"

class CParticlesPlayer;
class CPhysicObject;
class CPhysicsShellHolder;
class CSE_Abstract;
class ICollisionDamageReceiver;
struct SHit;

class CDestroyablePhysicsObject : public CPhysicObject,
                                  public CPHDestroyable,
                                  public CPHCollisionDamageReceiver,
                                  public CHitImmunity,
                                  public CDamageManager
{
protected:
    using inherited = CPhysicObject;

private:
    float m_fHealth;
    ref_sound m_destroy_sound;
    shared_str m_destroy_particles;
    xr_vector<pcstr> hit_object_name;

public:
    CDestroyablePhysicsObject();
    ~CDestroyablePhysicsObject() override;
    CPhysicsShellHolder* PPhysicsShellHolder() override;
    bool net_Spawn(CSE_Abstract* DC) override;
    void net_Destroy() override;
    void Hit(SHit* pHDS) override;
    void InitServerObject(CSE_Abstract* D) override;
    ICollisionDamageReceiver* PHCollisionDamageReceiver() override { return (this); }
    IFactoryObject* _construct() override;
    CPhysicsShellHolder* cast_physics_shell_holder() override { return this; }
    CParticlesPlayer* cast_particles_player() override { return this; }
    CPHDestroyable* ph_destroyable() override { return this; }
    void shedule_Update(u32 dt) override;
    bool CanRemoveObject() override;
    void OnChangeVisual() override;

protected:
    void Destroy(const IGameObject* by);

private:
};
