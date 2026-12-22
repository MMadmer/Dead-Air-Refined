#pragma once
#include "PHSimpleCharacter.h"
#include "PHActorCharacterInline.h"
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
    CPHCharacter* m_character;
    ERestrictionType m_type;

    dGeomID m_restrictor;
    dGeomID m_restrictor_transform;
    float m_restrictor_radius;
    void SetObjectContactCallback(ObjectContactCallbackFun* callback);
    void SetMaterial(u16 material);
    void Create(CPHCharacter* ch, dVector3 sizes);
    void Destroy();
    void SetPhysicsRefObject(IPhysicsShellHolder* ref_object);
    void SetRadius(float r);
};

template <ERestrictionType Ttype>
struct TPHCharacterRestrictor : public SPHCharacterRestrictor
{
    TPHCharacterRestrictor() : SPHCharacterRestrictor(Ttype) {}
    void Create(CPHCharacter* ch, dVector3 sizes)
    {
        dGeomUserDataSetObjectContactCallback(m_restrictor, RestrictorCallBack);
    }
    static void RestrictorCallBack(bool& do_colide, bool bo1, dContact& c, SGameMtl* material_1, SGameMtl* material_2)
    {
        do_colide = false;
        dBodyID b1 = dGeomGetBody(c.geom.g1);
        dBodyID b2 = dGeomGetBody(c.geom.g2);
        if (!(b1 && b2))
            return;
        dxGeomUserData* ud1 = retrieveGeomUserData(c.geom.g1);
        dxGeomUserData* ud2 = retrieveGeomUserData(c.geom.g2);
        if (!(ud1 && ud2))
            return;

        CPHObject* o1 = nullptr;
        if (ud1)
            o1 = ud1->ph_object;
        CPHObject* o2 = nullptr;
        if (ud2)
            o2 = ud2->ph_object;
        if (!(o1 && o2))
            return;
        if (o1->CastType() != CPHObject::tpCharacter || o2->CastType() != CPHObject::tpCharacter)
            return;

        CPHCharacter* ch1 = static_cast<CPHCharacter*>(o1);
        CPHCharacter* ch2 = static_cast<CPHCharacter*>(o2);

        if (bo1)
        {
            ch1->ChooseRestrictionType(Ttype, c.geom.depth, ch2);
            do_colide = ch2->TouchRestrictor(Ttype);
        }
        else
        {
            ch2->ChooseRestrictionType(Ttype, c.geom.depth, ch1);
            do_colide = ch1->TouchRestrictor(Ttype);
        }
    }
};
using RESRICTORS_V = xr_vector<SPHCharacterRestrictor*>;
using RESTRICTOR_I = RESRICTORS_V::iterator;

// typedef SPHCharacterRestrictor*		RESRICTORS_V[2];
// typedef SPHCharacterRestrictor**	RESTRICTOR_I;
IC RESTRICTOR_I begin(RESRICTORS_V& v)
{
    // return v;
    return v.begin();
}

IC RESTRICTOR_I end(RESRICTORS_V& v)
{
    // return v+sizeof(RESRICTORS_V)/sizeof(SPHCharacterRestrictor*);
    return v.end();
}

class CPHActorCharacter : public CPHSimpleCharacter
{
    using inherited = CPHSimpleCharacter;

    RESRICTORS_V m_restrictors;
    float m_speed_goal;
    bool b_single_game;

public:
    using stalker_restrictor = TPHCharacterRestrictor<rtStalker>;
    using stalker_small_restrictor = TPHCharacterRestrictor<rtStalkerSmall>;
    using medium_monster_restrictor = TPHCharacterRestrictor<rtMonsterMedium>;

public:
    CPHActorCharacter* CastActorCharacter() override { return this; }
    void SetObjectContactCallback(ObjectContactCallbackFun* callback) override;
    void SetMaterial(u16 material) override;
    void Create(dVector3 sizes) override;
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
