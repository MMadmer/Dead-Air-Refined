#pragma once
#include "PHSimpleCharacter.h"
#include "ExtendedGeom.h"

class CPhysicShellHolder;
struct SPHCharacterRestrictor
{
    SPHCharacterRestrictor(ERestrictionType Ttype)
    {
        m_type = Ttype;
        m_character = nullptr;
        m_restrictor = nullptr;
        m_restrictor_transform = nullptr;
        m_restrictor_radius = 0.1f;
    }
    ~SPHCharacterRestrictor() { Destroy(); };
    CPHCharacterBase* m_character;
    ERestrictionType m_type;

    dGeomID m_restrictor;
    dGeomID m_restrictor_transform;
    float m_restrictor_radius;
    void SetObjectContactCallback(ObjectContactCallbackFun* callback);
    void SetMaterial(u16 material);
    void Create(CPHCharacterBase* ch, const Fvector& sizes);
    void Destroy();
    void SetPhysicsRefObject(IPhysicsShellHolder* ref_object);
    void SetRadius(float r);
};

template <ERestrictionType Ttype>
struct TPHCharacterRestrictor : public SPHCharacterRestrictor
{
    TPHCharacterRestrictor() : SPHCharacterRestrictor(Ttype) {}
    void Create() { dGeomUserDataSetObjectContactCallback(m_restrictor, RestrictorCallBack); }
    static void RestrictorCallBack(bool& do_collide, SPHContact& contact)
    {
        do_collide = false;
        if (!contact.own.character || !contact.other.character)
            return;
        contact.own.character->ChooseRestrictionType(Ttype, contact.depth, contact.other.character);
        do_collide = static_cast<CPHCharacterBase*>(contact.other.character)->TouchRestrictor(Ttype);
    }
};
using RESRICTORS_V = xr_vector<SPHCharacterRestrictor*>;
using RESTRICTOR_I = RESRICTORS_V::iterator;

IC RESTRICTOR_I begin(RESRICTORS_V& v)
{
    return v.begin();
}

IC RESTRICTOR_I end(RESRICTORS_V& v)
{
    return v.end();
}

class CPHActorCharacter : public CPHSimpleCharacter
{
    using inherited = CPHSimpleCharacter;

    RESRICTORS_V m_restrictors;
    bool b_single_game;

public:
    using stalker_restrictor = TPHCharacterRestrictor<rtStalker>;
    using stalker_small_restrictor = TPHCharacterRestrictor<rtStalkerSmall>;
    using medium_monster_restrictor = TPHCharacterRestrictor<rtMonsterMedium>;

public:
    CPHActorCharacter* CastActorCharacter() override { return this; }
    void SetObjectContactCallback(ObjectContactCallbackFun* callback) override;
    void SetMaterial(u16 material) override;
    void Create(const Fvector& sizes) override;
    void Destroy() override;
    void SetPhysicsRefObject(IPhysicsShellHolder* ref_object) override;
    void SetAcceleration(Fvector accel) override;
    void Disable() override;
    void Jump(const Fvector& jump_velocity) override;
    void InitContact(dContact* c, bool& do_collide, u16 material_idx_1, u16 material_idx_2) override;
    void SetRestrictorRadius(ERestrictionType rtype, float r) override;
    void ChooseRestrictionType(ERestrictionType my_type, float my_depth, CPHCharacter* ch) override;
    CPHActorCharacter(bool single_game);
    ~CPHActorCharacter() override;

private:
    void ValidateWalkOn() override;
    bool CanJump();
    void update_last_material() override;
    void PhTune(dReal step) override;

private:
    void ClearRestrictors();
    RESTRICTOR_I Restrictor(ERestrictionType rtype);
};
