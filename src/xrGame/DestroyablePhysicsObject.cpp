#include "pch_script.h"
#include "PhysicObject.h"
#include "Hit.h"
#include "DestroyablePhysicsObject.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "Include/xrRender/Kinematics.h"
#include "xrServer_Objects_ALife.h"
#include "xrEngine/game_object_space.h"
#include "xrScriptEngine/script_callback_ex.h"
#include "script_game_object.h"
#include "xrPhysics/PhysicsShell.h"
#include "GameObject.h"
#include "ParticlesPlayer.h"
#include "PhysicsShellHolder.h"
#include "xrServerEntities/xrServer_Object_Base.h"
#include "xrServerEntities/xrServer_Objects.h"
#include "xrServerEntities/xrServer_Space.h"
#include "xrEngine/Feel_Touch.h"

#ifdef DEBUG
#include "xrPhysics/IPHWorld.h"

#endif
CDestroyablePhysicsObject::CDestroyablePhysicsObject() { m_fHealth = 1.f; }
CDestroyablePhysicsObject::~CDestroyablePhysicsObject() {}
void CDestroyablePhysicsObject::OnChangeVisual()
{
    if (m_pPhysicsShell)
    {
        m_pPhysicsShell->Deactivate();
        xr_delete(m_pPhysicsShell);
        VERIFY(!Visual());
    }
    inherited::OnChangeVisual();
}
CPhysicsShellHolder* CDestroyablePhysicsObject::PPhysicsShellHolder() { return cast_physics_shell_holder(); }
void CDestroyablePhysicsObject::net_Destroy()
{
    inherited::net_Destroy();
    CPHDestroyable::RespawnInit();
    CPHCollisionDamageReceiver::Clear();
}

bool CDestroyablePhysicsObject::net_Spawn(CSE_Abstract* DC)
{
    BOOL res = inherited::net_Spawn(DC);
    IKinematics* K = smart_cast<IKinematics*>(Visual());
    CInifile* ini = K->LL_UserData();
    CPHDestroyable::Init();
    if (ini && ini->section_exist("destroyed"))
        CPHDestroyable::Load(ini, "destroyed");

    CDamageManager::reload("damage_section", ini);
    if (ini)
    {
        if (ini->section_exist("immunities"))
            CHitImmunity::LoadImmunities("immunities", ini);
        CPHCollisionDamageReceiver::Init();
        if (ini->section_exist("sound"))
            m_destroy_sound.create(ini->r_string("sound", "break_sound"), st_Effect, sg_SourceType);
        if (ini->section_exist("particles"))
            m_destroy_particles = ini->r_string("particles", "destroy_particles");
        if (ini->section_exist("hit_from"))
        {
            CInifile::Sect& data = ini->r_section("hit_from");
            if (data.Data.size() > 0)
            {
                for (auto I = data.Data.cbegin(); I != data.Data.cend(); ++I)
                    hit_object_name.push_back(I->first.c_str());
            }
        }
    }
    CParticlesPlayer::LoadParticles(K);
    RunStartupAnim(DC);
    return res;
}

// void CDestroyablePhysicsObject::Hit							(float P,Fvector &dir,IGameObject *who,s16
// element,Fvector
// p_in_object_space, float impulse,  ALife::EHitType hit_type)
void CDestroyablePhysicsObject::Hit(SHit* pHDS)
{
    SHit HDS = *pHDS;
    IGameObject* who = HDS.who;
    if (const auto& listener = callback(GameObject::eHit))
        listener(lua_game_object(), HDS.power, HDS.dir, who ? who->lua_game_object() : nullptr, HDS.bone());

    if (!hit_object_name.empty() && (!who || std::find(hit_object_name.begin(), hit_object_name.end(), who->Name()) == hit_object_name.end()))
        return;

    // Props have no line for the second attack of a knife; creatures take it for a wound as well.
    const ALife::EHitType immunity = HDS.hit_type == ALife::eHitTypeWound_2 ? ALife::eHitTypeWound : HDS.hit_type;
    HDS.power = CHitImmunity::AffectHit(HDS.power, immunity);
    float hit_scale = 1.f, wound_scale = 1.f;
    CDamageManager::HitScale(HDS.bone(), hit_scale, wound_scale);
    HDS.power *= hit_scale;
    inherited::Hit(&HDS);
    m_fHealth -= HDS.power;
    if (m_fHealth <= 0.f)
    {
        CPHDestroyable::SetFatalHit(HDS);
        if (CPHDestroyable::CanDestroy())
            Destroy(HDS.initiator());
    }
}
void CDestroyablePhysicsObject::Destroy(const IGameObject* by)
{
    VERIFY(!physics_world()->Processing());
    const CGameObject* who_object = smart_cast<const CGameObject*>(by);
    if (const auto& listener = callback(GameObject::eDeath))
        listener(lua_game_object(), who_object ? who_object->lua_game_object() : nullptr);
    CPHDestroyable::Destroy(ID(), "physic_destroyable_object");
    if (m_destroy_sound._handle())
    {
        m_destroy_sound.play_at_pos(this, Position());
    }
    if (m_destroy_particles.c_str())
    {
        Fmatrix m;
        m.identity();
        /////////////////////////////////////////////////
        m.j.set(0, 1.f, 0);
        ///////////////////////////////////////////////

        Fvector hdir;
        hdir.set(CPHDestroyable::FatalHit().direction());

        if (fsimilar(_abs(m.j.dotproduct(hdir)), 1.f, EPS_L))
        {
            do
            {
                hdir.random_dir();
            } while (fsimilar(_abs(m.j.dotproduct(hdir)), 1.f, EPS_L));
        }
        m.i.crossproduct(m.j, hdir);
        m.i.normalize();
        m.k.crossproduct(m.i, m.j);
        StartParticles(m_destroy_particles, m, ID());
    }
    SheduleRegister();
}
void CDestroyablePhysicsObject::InitServerObject(CSE_Abstract* D)
{
    CSE_PHSkeleton* ps = smart_cast<CSE_PHSkeleton*>(D);
    R_ASSERT(ps);
    if (ps->_flags.test(CSE_PHSkeleton::flSpawnCopy))
        inherited::InitServerObject(D);
    else
        CPHDestroyable::InitServerObject(D);

    CSE_ALifeObjectPhysic* PO = smart_cast<CSE_ALifeObjectPhysic*>(D);
    if (PO)
        PO->type = epotSkeleton;
}
void CDestroyablePhysicsObject::shedule_Update(u32 dt)
{
    inherited::shedule_Update(dt);
    CPHDestroyable::SheduleUpdate(dt);
}

bool CDestroyablePhysicsObject::CanRemoveObject()
{
    return !CParticlesPlayer::IsPlaying() && !m_destroy_sound._feedback(); //&& sound!
}
IFactoryObject* CDestroyablePhysicsObject::_construct()
{
    CDamageManager::_construct();
    return inherited::_construct();
}
