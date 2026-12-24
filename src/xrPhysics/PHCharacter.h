#pragma once

#include "PhysicsExternalCommon.h"
#include "xrEngine/IPhysicsShell.h"
#include "xrServerEntities/PHSynchronize.h"
#include "xrServerEntities/alife_space.h"

class CPHActorCharacter;
class ICollisionDamageInfo;
class IClimableObject;
class IElevatorState;
class IPhysicsShellHolder;
namespace ALife
{
enum EHitType : u32;
}
enum EEnvironment { peOnGround, peAtWall, peInAir };

// The body of a walking creature. Sizes are the full sides of the box the creature fits in, its foot at the position.
class XR_NOVTABLE CPHCharacter : public CPHSynchronize, public IPhysicsElement
{
public:
    // Life.
    virtual void Create(const Fvector& sizes) = 0;
    virtual void Destroy() = 0;
    virtual bool Exists() const = 0;
    virtual void Reinit() = 0;
    virtual void Enable() = 0;
    virtual void Disable() = 0;
    virtual bool IsEnabled() = 0;
    virtual void Freeze() = 0;
    virtual void UnFreeze() = 0;
    virtual void step(float seconds) = 0;
    virtual void SetPhysicsRefObject(IPhysicsShellHolder* ref_object) = 0;
    virtual IPhysicsShellHolder* PhysicsRefObject() = 0;
    virtual void NetRelcase(IPhysicsShellHolder* O) = 0;
    virtual CPHActorCharacter* CastActorCharacter() = 0;

    // Body.
    virtual void SetBox(const Fvector& sizes) = 0;
    virtual float FootRadius() = 0;
    virtual void SetMas(float mass) = 0;
    virtual float Mass() = 0;
    virtual void SetApplyGravity(BOOL flag) = 0;
    virtual void fix_body_rotation() = 0;

    // Place and motion.
    virtual void SetPosition(const Fvector& pos) = 0;
    virtual void GetPosition(Fvector& vpos) = 0;
    virtual void IPosition(Fvector& pos) = 0;
    virtual void GetBodyPosition(Fvector& vpos) = 0;
    virtual const Fvector& BodyPosition() const = 0;
    virtual void get_body_position(Fvector& p) = 0;
    virtual void GetFootCenter(Fvector& vpos) = 0;
    virtual void DeathPosition(Fvector& deathPos) = 0;
    virtual bool TryPosition(Fvector pos, bool exact_state) = 0;
    virtual void GetDesiredPosition(Fvector& dpos) = 0;
    virtual void SetVelocity(Fvector vel) = 0;
    virtual void GetVelocity(Fvector& vvel) const = 0;
    virtual void GetSavedVelocity(Fvector& vvel) = 0;
    virtual void GetSmothedVelocity(Fvector& vvel) = 0;
    virtual void ApplyImpulse(const Fvector& dir, float P) = 0;
    virtual void ApplyForce(const Fvector& force) = 0;
    virtual void ApplyForce(const Fvector& dir, float force) = 0;
    virtual void ApplyForce(float x, float y, float z) = 0;
    virtual void setForce(const Fvector& force) = 0;

    // Control.
    virtual void SetAcceleration(Fvector accel) = 0;
    virtual void SetMaximumVelocity(float vel) = 0;
    virtual float GetMaximumVelocity() = 0;
    virtual void SetJupmUpVelocity(float velocity) = 0;
    virtual void SetAirControlFactor(float factor) = 0;
    virtual void SetCamDir(const Fvector& cam_dir) = 0;
    virtual void Jump(const Fvector& jump_velocity) = 0;
    virtual bool JumpState() = 0;
    virtual void SetForcedPhysicsControl(bool v) = 0;
    virtual bool ForcedPhysicsControl() = 0;
    virtual float& FrictionFactor() = 0;
    virtual void SetElevator(IClimableObject* climable) = 0;
    virtual IElevatorState* ElevatorState() = 0;

    // What it stands on.
    virtual EEnvironment CheckInvironment() = 0;
    virtual bool ContactWas() = 0;
    // What bears it and moves by itself: a lift, a platform, the deck of a vehicle.
    virtual const Fvector& SupportVelocity() const = 0;
    virtual float SupportTurn() const = 0; // radians a second, as the heading grows
    virtual void GroundNormal(Fvector& norm) = 0;
    virtual u16 ContactBone() = 0;
    virtual void SetMaterial(u16 material) = 0;
    virtual void SetPLastMaterialIDX(u16* p) = 0;
    virtual const u16& LastMaterialIDX() const = 0;
    virtual u16 InjuriousMaterialIDX() const = 0;
    virtual void update_last_material() = 0;

    // Contacts.
    virtual void collision_enable() = 0;
    virtual void collision_disable() = 0;
    virtual void SetNonInteractive(bool v) = 0;
    // Between the two the character leaves its contacts to the callback alone.
    virtual void SwitchOFFInitContact() = 0;
    virtual void SwitchInInitContact() = 0;
    virtual void SetObjectContactCallback(ObjectContactCallbackFun* callback) = 0;
    virtual ObjectContactCallbackFun* ObjectContactCallBack() = 0;
    virtual void SetWheelContactCallback(ObjectContactCallbackFun* callback) = 0;
    virtual void SetStaticContactCallBack(ContactCallbackFun* callback) = 0;
    virtual const ICollisionDamageInfo* CollisionDamageInfo() const = 0;
    virtual ICollisionDamageInfo* CollisionDamageInfo() = 0;
    virtual void SetCollisionDamageFactor(float f) = 0;
    virtual void SetHitType(ALife::EHitType type) = 0;

    // The distance the actor keeps to other creatures.
    virtual void SetRestrictionType(ERestrictionType rt) = 0;
    virtual void SetRestrictorRadius(ERestrictionType rtype, float r) = 0;
    virtual void ChooseRestrictionType(ERestrictionType my_type, float my_depth, CPHCharacter* ch) = 0;
    virtual bool UpdateRestrictionType(CPHCharacter* ach) = 0;
    virtual void SetObjectRadius(float R) = 0;
    virtual void SetActorMovable(bool v) = 0;
};

// Pushes the own character out of what it meets and nothing else: a character led along a path.
void virtual_move_collide_callback(bool& do_collide, SPHContact& contact);
CPHCharacter* create_ai_character();
CPHCharacter* create_actor_character(bool single_game);
