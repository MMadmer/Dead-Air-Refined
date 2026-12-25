// DummyObject.h: interface for the CHangingLamp class.
//
//////////////////////////////////////////////////////////////////////

#ifndef BreakableObjectH
#define BreakableObjectH

#pragma once

#include "PhysicsShellHolder.h"
#include "xrEngine/Feel_Touch.h"
#include "xrPhysics/icollisiondamagereceiver.h"

#include "PhysicsShellHolder.h"
#include "xrEngine/Feel_Touch.h"
#include "xrPhysics/icollisiondamagereceiver.h"

#include "PhysicsShellHolder.h"
#include "xrEngine/Feel_Touch.h"
#include "xrPhysics/icollisiondamagereceiver.h"

#include "PhysicsShellHolder.h"
#include "xrEngine/Feel_Touch.h"
#include "xrPhysics/icollisiondamagereceiver.h"

#include "PhysicsShellHolder.h"
#include "xrEngine/Feel_Touch.h"
#include "xrPhysics/icollisiondamagereceiver.h"

#include "PhysicsShellHolder.h"
#include "xrPhysics/icollisiondamagereceiver.h"

class CSE_Abstract;
struct SHit;

#include "PhysicsShellHolder.h"
#include "xrPhysics/icollisiondamagereceiver.h"

class IPHStaticGeomShell;

// A pane: whole it is a part of the level's statics, broken it is debris (debris.h) and no object any more.
class CBreakableObject : public CPhysicsShellHolder, public ICollisionDamageReceiver
{
    using inherited = CPhysicsShellHolder;

private:
    bool b_resived_damage;
    bool m_broken;
    float m_max_frame_damage;
    float m_damage_threshold{5.f};
    float m_health_threshhold{};
    float m_immunity_factor{0.1f};
    float m_remove_time{}; // of the shards, seconds
    Fvector m_contact_damage_pos;
    Fvector m_contact_damage_dir;

    float fHealth;
    IPHStaticGeomShell* m_pUnbrokenObject;

public:
    CBreakableObject();
    ~CBreakableObject() override;

    void Load(LPCSTR section) override;
    bool net_Spawn(CSE_Abstract* DC) override;
    void net_Destroy() override;
    bool renderable_ShadowGenerate() override { return false; }
    bool renderable_ShadowReceive() override { return true; }
    void Hit(SHit* pHDS) override;

    void net_Export(NET_Packet& P) override;
    bool UsedAI_Locations() override;

private:
    void Init();
    void CreateUnbroken();
    void DestroyUnbroken();
    bool BreaksFrom(const SHit& hit);
    void Shatter(const SHit& hit);
    void ProcessDamage();
    void enable_notificate() override;

    ICollisionDamageReceiver* PHCollisionDamageReceiver() override { return (this); }
    void CollisionHit(u16 source_id, u16 bone_id, float power, const Fvector& dir, Fvector& pos) override;
};

#endif // BreakableObjectH
