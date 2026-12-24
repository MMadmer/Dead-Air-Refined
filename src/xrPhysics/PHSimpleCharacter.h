#pragma once
#include "PHCharacter.h"
#include "Physics.h"
#include "MathUtils.h"
#include "ElevatorState.h"
#include "IColisiondamageInfo.h"
#include "xrCDB/xr_collide_defs.h"

namespace ALife
{
enum EHitType : u32;
};
#ifdef DEBUG
#include "debug_output.h"
#endif
class ICollisionHitCallback;

class CPHSimpleCharacter : public CPHCharacter, ICollisionDamageInfo
{
    using inherited = CPHCharacter;

private:
    collide::rq_results RQR;

protected:
    CElevatorState m_elevator_state;
////////////////////////////damage////////////////////////////////////////
#ifdef DEBUG
public:
#endif
    struct SCollisionDamageInfo
    {
        SCollisionDamageInfo();
        void Construct();
        float ContactVelocity() const;
        void HitDir(Fvector& dir) const;
        IC const Fvector& HitPos() const { return cast_fv(m_damege_contact.geom.pos); }
        void Reinit();
        dContact m_damege_contact;
        ICollisionHitCallback* m_hit_callback;
        u16 m_obj_id;
        float m_dmc_signum;
        enum
        {
            ctStatic,
            ctObject
        } m_dmc_type;
        ALife::EHitType m_hit_type;
        bool is_initiated;
        mutable float m_contact_velocity;
    };
#ifdef DEBUG
    SCollisionDamageInfo& dbg_get_collision_dmg_info() { return m_collision_damage_info; }
#endif
protected:
    SCollisionDamageInfo m_collision_damage_info;
    /////////////////////////// callback
    ObjectContactCallbackFun* m_object_contact_callback;
    ////////////////////////// geometry
    Fvector m_last_move;
    dGeomID m_geom_shell;
    dGeomID m_wheel;
    dGeomID m_hat;
    dGeomID m_cap;

    dGeomID m_hat_transform;
    dGeomID m_wheel_transform;
    dGeomID m_shell_transform;
    dGeomID m_cap_transform;

    dSpaceID m_space;

    dReal m_radius;
    dReal m_cyl_hight;
    ///////////////////////////////////
    ////////////////////////// movement
    dVector3 m_control_force;
    Fvector m_acceleration;
    Fvector m_cam_dir;
    dVector3 m_wall_contact_normal;
    dVector3 m_ground_contact_normal;
    dVector3 m_clamb_depart_position;
    dVector3 m_depart_position;
    dVector3 m_wall_contact_position;
    dVector3 m_ground_contact_position;
    dReal jump_up_velocity; //=6.0f;//5.6f;
    dReal m_collision_damage_factor;
    dReal m_max_velocity;

    float m_air_control_factor;

    dVector3 m_jump_depart_position;
    dVector3 m_death_position;
    Fvector m_jump_accel;
    // What bears the character and moves by itself: a lift, a platform, the deck of a vehicle. Its own movement is
    // reckoned against it, and in the air against what it has left.
    struct SSupport
    {
        dBodyID body{}; // to be compared alone, it may be gone
        Fvector velocity{};
        float turn{}; // radians a second, as the heading grows
    };
    SSupport m_support;
    SSupport m_ground; // of the step in progress, by its ground contact

    Fvector m_last_environment_update;
    u16 m_last_picked_material;
    // movement state
    bool is_contact;
    bool was_contact;
    bool b_depart;
    bool b_meet;
    bool b_side_contact;
    bool b_was_side_contact;
    bool b_any_contacts;
    bool b_air_contact_state;

    bool b_valide_ground_contact;
    bool b_valide_wall_contact;
    // Whether the current wall contact belongs to something a step assist may climb over:
    // static geometry or a free physics body, but never a live character capsule.
    bool m_wall_contact_steppable;
    bool b_on_object;
    bool b_was_on_object;
    bool b_on_ground;
    bool b_lose_ground;
    bool b_collision_restrictor_touch;
    u32 m_contact_count;

    bool is_control;
    bool b_meet_control;
    bool b_lose_control;
    bool was_control;
    bool b_stop_control;
    bool b_depart_control;
    bool b_jump;
    bool b_jumping;
    bool b_clamb_jump;
    bool b_external_impulse;
    u64 m_ext_impuls_stop_step;
    Fvector m_ext_imulse;
    bool b_death_pos;
    bool b_foot_mtl_check;
    dReal m_friction_factor;
    bool b_non_interactive;

public:
    CPHSimpleCharacter();
    ~CPHSimpleCharacter() override { Destroy(); }
    /////////////////CPHObject//////////////////////////////////////////////
    void PhDataUpdate(dReal step) override;
    void PhTune(dReal step) override;
    void InitContact(dContact* c, bool& do_collide, u16 /*material_idx_1*/, u16 /*material_idx_2*/) override;
    dSpaceID dSpace() override { return m_space; }
    dGeomID dSpacedGeom() override { return (dGeomID)m_space; }
    void get_spatial_params() override;
    /////////////////CPHCharacter////////////////////////////////////////////
public:
    // update

    // Check state
    bool ContactWas() override
    {
        if (b_meet_control)
        {
            b_meet_control = false;
            return true;
        }
        else
            return false;
    }
    EEnvironment CheckInvironment() override;
    void GroundNormal(Fvector& norm) override;
    const ICollisionDamageInfo* CollisionDamageInfo() const override { return this; }
    ICollisionDamageInfo* CollisionDamageInfo() override { return this; }
private:
    float ContactVelocity() const override { return m_collision_damage_info.ContactVelocity(); }
    void HitDir(Fvector& dir) const override { return m_collision_damage_info.HitDir(dir); }
    const Fvector& HitPos() const override { return m_collision_damage_info.HitPos(); }
    u16 DamageInitiatorID() const override;
    IGameObject* DamageInitiator() const override;
    ALife::EHitType HitType() const override { return m_collision_damage_info.m_hit_type; };
    void SetInitiated() override;
    bool IsInitiated() const override;
    bool GetAndResetInitiated() override;
    void SetHitType(ALife::EHitType type) override { m_collision_damage_info.m_hit_type = type; };
    ICollisionHitCallback* HitCallback() const override;
    void Reinit() override { m_collision_damage_info.Reinit(); };
public:
    // Creating
    void Create(dVector3 sizes) override;
    void Destroy() override;
    void Disable() override;
    void EnableObject(CPHObject* obj) override;
    void Enable() override;
    void SetBox(const dVector3& sizes) override;
    bool UpdateRestrictionType(CPHCharacter* ach) override;
    // get-set
    void SetObjectContactCallback(ObjectContactCallbackFun* callback) override;
    void SetObjectContactCallbackData(void* data) override;
    void SetWheelContactCallback(ObjectContactCallbackFun* callback) override;

private:
    void RemoveObjectContactCallback(ObjectContactCallbackFun* callback);
    void AddObjectContactCallback(ObjectContactCallbackFun* callback);
    static void TestRestrictorContactCallbackFun(
        bool& do_colide, bool bo1, dContact& c, SGameMtl* material_1, SGameMtl* material_2);

public:
    ObjectContactCallbackFun* ObjectContactCallBack() override;
    void SetStaticContactCallBack(ContactCallbackFun* calback) override;
    void SwitchOFFInitContact() override;
    void SwitchInInitContact() override;
    void SetAcceleration(Fvector accel) override;
    Fvector GetAcceleration() override { return m_acceleration; };
    void SetCamDir(const Fvector& cam_dir) override;
    const Fvector& CamDir() const override { return m_cam_dir; }
    void SetMaterial(u16 material) override;
    void SetPosition(const Fvector& pos) override;
    void GetVelocity(Fvector& vvel) const override;
    void GetSmothedVelocity(Fvector& vvel) override;
    const Fvector& SupportVelocity() const override { return m_support.velocity; }
    float SupportTurn() const override { return m_support.turn; }
    void SetVelocity(Fvector vel) override;
    void SetAirControlFactor(float factor) override { m_air_control_factor = factor; }
    void SetElevator(IClimableObject* climable) override { m_elevator_state.SetElevator(climable); };
    CElevatorState* ElevatorState() override;
    void SetCollisionDamageFactor(float f) override { m_collision_damage_factor = f; }
    void GetPosition(Fvector& vpos) override;
    virtual void GetPreviousPosition(Fvector& pos);
    float FootRadius() override;
    void DeathPosition(Fvector& deathPos) override;
    void IPosition(Fvector& pos) override;
    u16 ContactBone() override;
    void ApplyImpulse(const Fvector& dir, const dReal P) override;
    void ApplyForce(const Fvector& force) override;
    void ApplyForce(const Fvector& dir, float force) override;
    void ApplyForce(float x, float y, float z) override;
    void AddControlVel(const Fvector& vel) override;
    void SetMaximumVelocity(dReal vel) override { m_max_velocity = vel; }
    dReal GetMaximumVelocity() override { return m_max_velocity; }
    void SetJupmUpVelocity(dReal velocity) override { jump_up_velocity = velocity; }
    bool JumpState() override { return b_jumping || b_jump; };
    const Fvector& ControlAccel() const override { return m_acceleration; }
    bool TouchRestrictor(ERestrictionType rttype) override;
    float& FrictionFactor() override { return m_friction_factor; }
    void SetMas(dReal mass) override;
    float Mass() override { return m_mass; };
    void SetPhysicsRefObject(IPhysicsShellHolder* ref_object) override;
    void SetNonInteractive(bool v) override;
    bool IsEnabled() override
    {
        if (!b_exist)
            return false;
        return !!dBodyIsEnabled(m_body);
    }
    void GetBodyPosition(Fvector& vpos) override
    {
        VERIFY(b_exist);
        vpos = cast_fv(dBodyGetPosition(m_body));
    }
    const Fvector& BodyPosition() const override
    {
        VERIFY(b_exist && m_body);
        return cast_fv(dBodyGetPosition(m_body));
    }

    void get_State(SPHNetState& state) override;
    void set_State(const SPHNetState& state) override;
    virtual void ValidateWalkOn();
    bool ValidateWalkOnMesh();
    bool ValidateWalkOnObject();

protected:
    bool TryStepAssist();
    bool StepAssistHeadroomClear();

public:

private:
    void CheckCaptureJoint();
    void ApplyAcceleration();
    SSupport GroundOf(dBodyID body, CPHObject* object, const dReal* point) const;
    void UpdateSupport(dReal step);

    u16 RetriveContactBone();
    void SafeAndLimitVelocity();
    virtual void UpdateStaticDamage(dContact* c, SGameMtl* tri_material, bool bo1);
    void UpdateDynamicDamage(dContact* c, u16 obj_material_idx, dBodyID b, bool bo1);
    IC void FootProcess(dContact* c, bool& do_collide, bool bo);
    IC void foot_material_update(u16 tri_material, u16 foot_material_idx);
    static void TestPathCallback(
        bool& do_colide, bool bo1, dContact& c, SGameMtl* /*material_1*/, SGameMtl* /*material_2*/);
    void Collide() override;
    void OnStartCollidePhase();

private:
    void Freeze() override { CPHObject::Freeze(); }
    void UnFreeze() override { CPHObject::UnFreeze(); }
    void step(float dt) override { CPHObject::step(dt); }
    void collision_disable() override { CPHObject::collision_disable(); }
    void collision_enable() override { CPHObject::collision_enable(); }
    void NetRelcase(IPhysicsShellHolder* O) override;

protected:
    void get_Box(Fvector& sz, Fvector& c) const override;

protected:
    void update_last_material() override;

public:
#ifdef DEBUG
    virtual void OnRender();
#endif
};

const dReal def_spring_rate = 0.5f;
const dReal def_dumping_rate = 20.1f;

IC bool ignore_material(u16 material_idx)
{
    SGameMtl* material = GMLib.GetMaterialByIdx(material_idx);
    return !!material->Flags.test(SGameMtl::flActorObstacle);
}
