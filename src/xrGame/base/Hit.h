#pragma once

#include "Common/world/HitType.h"

class IGameObject;

struct SHit
{
    SHit(float powerA, Fvector& dirA, IGameObject* whoA, u16 elementA, Fvector p_in_bone_spaceA, float impulseA,
        ALife::EHitType hit_typeA, float armor_piercingA /*=0.0f*/, bool AimBullet /*=false*/);

    SHit();
    bool is_valide() const;
    void invalidate();
    IC float damage() const
    {
        VERIFY(is_valide());
        return power;
    }
    IC const Fvector& direction() const
    {
        VERIFY(is_valide());
        return dir;
    }
    IC const IGameObject* initiator() const
    {
        VERIFY(is_valide());
        return who;
    }
    IC u16 bone() const
    {
        VERIFY(is_valide());
        return boneID;
    }
    IC const Fvector& bone_space_position() const
    {
        VERIFY(is_valide());
        return p_in_bone_space;
    }
    IC float phys_impulse() const
    {
        VERIFY(is_valide());
        return impulse;
    }
    IC ALife::EHitType type() const
    {
        VERIFY(is_valide());
        return hit_type;
    }

    float power;
    Fvector dir;
    IGameObject* who;
    u16 whoID;
    u16 weaponID;
    u16 boneID;
    Fvector p_in_bone_space;
    float impulse;

    ALife::EHitType hit_type;
    float armor_piercing;
    bool add_wound;
    bool aim_bullet;
    float worn_share{1.f}; // of the protection of what is worn, that counts against it
    shared_str tag; // a word of the script that dealt it, for the handlers of mods (creature/before_hit.h)
};
