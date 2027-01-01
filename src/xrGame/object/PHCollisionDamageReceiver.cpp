#include "StdAfx.h"
#include "object/PHCollisionDamageReceiver.h"
#include "xrPhysics/IPhysicsShellHolder.h"
#include "xrCore/xr_ini.h"
#include "Include/xrRender/Kinematics.h"
#include "xrPhysics/PhysicsShell.h"
#include "base/game_event.h"
#include "object/GameObject.h"
#include "base/Hit.h"
#include "object/Level.h"
#include "object/PhysicsShellHolder.h"
#include "object/struck_things.h"

void CPHCollisionDamageReceiver::BoneInsert(u16 id, float k)
{
    R_ASSERT2(FindBone(id) == m_controled_bones.end(), "duplicate bone!");
    m_controled_bones.push_back(SControledBone(id, k));
}
void CPHCollisionDamageReceiver::Init()
{
    CPhysicsShellHolder* sh = PPhysicsShellHolder();
    IKinematics* K = smart_cast<IKinematics*>(sh->Visual());
    CInifile* ini = K->LL_UserData();
    if (ini->section_exist("collision_damage"))
    {
        CInifile::Sect& data = ini->r_section("collision_damage");
        for (const auto& item : data.Data)
        {
            u16 index = K->LL_BoneID(item.first.c_str());
            R_ASSERT3(index != BI_NONE, "Wrong bone name", item.first.c_str());
            BoneInsert(index, float(atof(item.second.c_str())));
            sh->PPhysicsShell()->add_BoneContactEvent(index, DamageReceiverCollisionCallback);
        }
    }
}

void CPHCollisionDamageReceiver::CollisionHit(u16 source_id, u16 bone_id, float power, const Fvector& dir, Fvector& pos)
{
    DAMAGE_BONES_I i = FindBone(bone_id);
    if (i == m_controled_bones.end())
        return;
    power *= i->second;
    if (power < g_struck_things->hurts_from)
        return;

    SHit HS;
    HS.whoID = source_id;
    HS.weaponID = source_id;
    HS.dir = dir;
    HS.power = power;
    HS.boneID = bone_id;
    HS.p_in_bone_space = pos;
    HS.impulse = 0.f;
    HS.hit_type = ALife::eHitTypeStrike;
    Level().Post(GameEvent::Hit(PPhysicsShellHolder()->ID(), HS));
}

void CPHCollisionDamageReceiver::Clear()
{
    m_controled_bones.clear();
}
