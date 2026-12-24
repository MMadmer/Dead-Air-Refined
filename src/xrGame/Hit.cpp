#include "StdAfx.h"
#include "alife_space.h"
#include "Hit.h"

#include "xrCore/Animation/Bone.hpp"
#include "xrPhysics/MathUtils.h"
#include "xrEngine/xr_object.h"

SHit::SHit(float powerA, Fvector& dirA, IGameObject* whoA, u16 elementA, Fvector p_in_bone_spaceA, float impulseA,
    ALife::EHitType hit_typeA, float armor_piercingA, bool AimBullet) : weaponID(0)
{
    power = powerA;
    dir.set(dirA);
    who = whoA;
    if (whoA)
        whoID = whoA->ID();
    else
        whoID = 0;
    boneID = elementA;
    p_in_bone_space.set(p_in_bone_spaceA);
    impulse = impulseA;

    hit_type = hit_typeA;
    armor_piercing = armor_piercingA;
    aim_bullet = AimBullet;
    add_wound = true;
}

SHit::SHit() { invalidate(); }
void SHit::invalidate()
{
    power = -phInfinity;
    dir.set(-phInfinity, -phInfinity, -phInfinity);
    who = nullptr;
    whoID = 0;
    weaponID = 0;

    boneID = BI_NONE;
    p_in_bone_space.set(-phInfinity, -phInfinity, -phInfinity);

    impulse = -phInfinity;
    hit_type = ALife::eHitTypeMax;

    armor_piercing = 0.0f;
    aim_bullet = false;
    add_wound = false;
}

bool SHit::is_valide() const { return hit_type != ALife::eHitTypeMax; }

#ifdef DEBUG
void SHit::_dump()
{
    Msg("SHit::_dump()---begin");
    Log("power=", power);
    Log("impulse=", impulse);
    Log("dir=", dir);
    Log("whoID=", whoID);
    Log("weaponID=", weaponID);
    Log("element=", boneID);
    Log("p_in_bone_space=", p_in_bone_space);
    Log("hit_type=", (int)hit_type);
    Log("armor_piercing=", armor_piercing);
    Msg("SHit::_dump()---end");
}
#endif
