#pragma once

#include "PHObject.h"
#include "PHInterpolation.h"
#include "PHDisabling.h"
#include "PHCharacter.h"
#include "ElevatorState.h"

class CPHAICharacter;

// What every character of the solver is made of: a body and its object in the world.
class CPHCharacterBase : public CPHCharacter, public CPHObject, public CPHDisablingTranslational
{
public:
    u64 m_creation_step;
    bool b_exist{};

protected:
    ////////////////////////// dynamic

    CPHInterpolation m_body_interpolation;
    dBodyID m_body;
    IPhysicsShellHolder* m_phys_ref_object{};

    dReal m_mass{};
    bool was_enabled_before_freeze{};

    /////////////////////////////////////////////////////////////////////////////
    /////////////////////////////////////////////////////////////////////////////
    ///////////////////////////////////////////////////////////////////
    u16* p_lastMaterialIDX;
    u16 lastMaterialIDX;
    u16 injuriousMaterialIDX;
    ///////////////////////////////////////////////////////////////////////////
    dVector3 m_safe_velocity;
    dVector3 m_safe_position{};
    dReal m_mean_y;

public:
private:
#ifdef DEBUG
    IPhysicsShellHolder* ref_object() override { return PhysicsRefObject(); }
#endif

protected:
    ERestrictionType m_new_restriction_type;
    ERestrictionType m_restriction_type;
    bool b_actor_movable;

    bool b_in_touch_resrtrictor;
    float m_current_object_radius;

public:
    ECastType CastType() override { return CPHObject::tpCharacter; }
    CPHActorCharacter* CastActorCharacter() override { return nullptr; }
    virtual CPHAICharacter* CastAICharacter() { return nullptr; }
    ERestrictionType RestrictionType() { return m_restriction_type; }
    void SetNewRestrictionType(ERestrictionType rt) { m_new_restriction_type = rt; }
    void SetRestrictionType(ERestrictionType rt) override { m_new_restriction_type = m_restriction_type = rt; }
    void SetObjectRadius(float R) override { m_current_object_radius = R; }
    float ObjectRadius() { return m_current_object_radius; }
    void ChooseRestrictionType(ERestrictionType my_type, float my_depth, CPHCharacter* ch) override {}
    void FreezeContent() override;
    void UnFreezeContent() override;
    dBodyID get_body() override { return m_body; }
    void fix_body_rotation() override;
    virtual dSpaceID dSpace() = 0;
    void get_body_position(Fvector& p) override;
    bool Exists() const override { return b_exist; }
    void Disable() override;
    void ReEnable() override { ; }
    void Enable() override; //!!
    bool ActorMovable() { return b_actor_movable; }
    void SetActorMovable(bool v) override { b_actor_movable = v; }
    void SetPLastMaterialIDX(u16* p) override { p_lastMaterialIDX = p; }
    const u16& LastMaterialIDX() const override { return *p_lastMaterialIDX; }
    u16 InjuriousMaterialIDX() const override { return injuriousMaterialIDX; }
    virtual bool TouchRestrictor(ERestrictionType rttype) = 0;
    void SetElevator(IClimableObject* climable) override {}
    void SetMaximumVelocity(float /**vel**/) override {} //!!
    float GetMaximumVelocity() override { return 0; }
    void SetJupmUpVelocity(float /**velocity**/) override {} //!!
    void IPosition(Fvector& /**pos**/) override {}
    u16 ContactBone() override { return 0; }
    void DeathPosition(Fvector& /**deathPos**/) override {}
    void ApplyImpulse(const Fvector& /**dir**/, float /**P**/) override {}
    virtual void AddControlVel(const Fvector& vel) = 0;
    void SetForcedPhysicsControl(bool v) override {}
    bool ForcedPhysicsControl() override { return false; }
    virtual const Fvector& CamDir() const = 0;
    virtual Fvector GetAcceleration() = 0;
    void SetApplyGravity(BOOL flag) override { dBodySetGravityMode(m_body, flag); }
    ObjectContactCallbackFun* ObjectContactCallBack() override { return nullptr; }
    void GetSavedVelocity(Fvector& vvel) override;
    void GetFootCenter(Fvector& vpos) override { vpos.set(*(Fvector*)dBodyGetPosition(m_body)); }
    void SetRestrictorRadius(ERestrictionType rtype, float r) override {}
    IPhysicsShellHolder* PhysicsRefObject() override { return m_phys_ref_object; }
    // AICharacter
    void GetDesiredPosition(Fvector& /**dpos**/) override {}
    virtual void SetDesiredPosition(const Fvector& /**pos**/) {}
    virtual void BringToDesired(float /**time**/, float /**velocity**/, float force = 1.f) {}
    bool TryPosition(Fvector /**pos**/, bool) override { return false; }
    virtual bool TouchBorder() { return false; }
    virtual void getForce(Fvector& force);
    void setForce(const Fvector& force) override;
    void get_State(SPHNetState& state) override;
    void set_State(const SPHNetState& state) override;
    void cv2obj_Xfrom(const Fquaternion& q, const Fvector& pos, Fmatrix& xform) override { ; }
    void cv2bone_Xfrom(const Fquaternion& q, const Fvector& pos, Fmatrix& xform) override { ; }
    virtual const Fvector& ControlAccel() const = 0;
    void CutVelocity(float l_limit, float a_limit) override;
    u16 get_elements_number() override { return 1; };
    CPHSynchronize* get_element_sync(u16 element) override
    {
        VERIFY(element == 0);
        return static_cast<CPHSynchronize*>(this);
    };
    CElevatorState* ElevatorState() override = 0;

    void Freeze() override { CPHObject::Freeze(); }
    void UnFreeze() override { CPHObject::UnFreeze(); }
    void step(float dt) override { CPHObject::step(dt); }
    void collision_disable() override { CPHObject::collision_disable(); }
    void collision_enable() override { CPHObject::collision_enable(); }

protected:
    const Fmatrix& XFORM() const override;
    void get_LinearVel(Fvector& velocity) const override;
    void get_AngularVel(Fvector& velocity) const override;
    u16 numberOfGeoms() const override { return 0; }
    const IPhysicsGeometry* geometry(u16 i) const override { return nullptr; }
    const Fvector& mass_Center() const override;

    virtual void get_xform(Fmatrix& form) const { form.set(XFORM()); }
    virtual bool collide_fluids() const { return true; }
public:
    void NetRelcase(IPhysicsShellHolder* O) override {}

    CPHCharacterBase();
    ~CPHCharacterBase() override;
};
