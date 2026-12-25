#pragma once

#include "GameObject.h"
#include "ParticlesPlayer.h"
#include "save_components.h"
#include "xrCore/BoneSet.h"
#include "xrEngine/IObjectPhysicsCollision.h"
#include "xrPhysics/IPhysicsShellHolder.h"

#include <optional>
#include "xrEngine/Feel_Touch.h"

class CPHSynchronize;
class CSE_Abstract;
class ICollisionDamageReceiver;
class ICollisionForm;
struct SHit;
namespace SaveBytes { class Reader; }
namespace SaveBytes { class Writer; }

class CPHDestroyable;
class CPHCollisionDamageReceiver;
class CPHSoundPlayer;
class IDamageSource;
class CPHSkeleton;
class CCharacterPhysicsSupport;
class ICollisionDamageInfo;
class CIKLimbsController;

class CPhysicsShellHolder : public CGameObject,
                            public CParticlesPlayer,
                            public IObjectPhysicsCollision,
                            public IPhysicsShellHolder

{
    bool b_sheduled;

    // Which bones past the first word of the set are shown: the base game's record of an object has no place for them, and
    // an object whose skeleton is that long keeps them beside it.
    class LongSkeleton final : public SaveComponents::State
    {
        const CPhysicsShellHolder& m_holder;

    public:
        BoneSet saved;
        bool known{};

        explicit LongSkeleton(const CPhysicsShellHolder& holder) : m_holder(holder) {}
        void save_state(SaveComponents::Writer& record) const override;
        void load_state(SaveComponents::Reader& record, u16 version) override;
    };
    xr_unique_ptr<LongSkeleton> m_long_skeleton;

    void attach_long_skeleton();

    std::optional<Fvector> m_launch_velocity;

public:
    void SheduleRegister()
    {
        if (!IsSheduled())
            shedule_register();
        b_sheduled = true;
    }
    void SheduleUnregister()
    {
        if (IsSheduled())
            shedule_unregister();
        b_sheduled = false;
    }
    IC bool IsSheduled() { return b_sheduled; }
public:
    using inherited = CGameObject;

    CPhysicsShell* m_pPhysicsShell;
    CPHSoundPlayer* m_phSoundPlayer;

    CPhysicsShellHolder();
    virtual ~CPhysicsShellHolder();

    // The velocity the body sets off with when it is made next, in place of the one along the object's front.
    void LaunchWith(const Fvector& velocity) { m_launch_velocity = velocity; }
    bool HasLaunchVelocity() const { return m_launch_velocity.has_value(); }
    IC CPhysicsShell*& PPhysicsShell() { return m_pPhysicsShell; }
    IC CPhysicsShellHolder* PhysicsShellHolder() { return this; }
    virtual const IObjectPhysicsCollision* physics_collision();
    virtual const IPhysicsShell* physics_shell() const;
    virtual IPhysicsShell* physics_shell();
    virtual const IPhysicsElement* physics_character() const;
    virtual CPHDestroyable* ph_destroyable() { return nullptr; }
    virtual ICollisionDamageReceiver* PHCollisionDamageReceiver() { return nullptr; }
    virtual CPHSkeleton* PHSkeleton() { return nullptr; }
    virtual CPhysicsShellHolder* cast_physics_shell_holder() { return this; }
    virtual CParticlesPlayer* cast_particles_player() { return this; }
    virtual IDamageSource* cast_IDamageSource() { return nullptr; }
    virtual CPHSoundPlayer* ph_sound_player() { return m_phSoundPlayer; }
    virtual CCharacterPhysicsSupport* character_physics_support() { return nullptr; }
    virtual const CCharacterPhysicsSupport* character_physics_support() const { return nullptr; }
    virtual CIKLimbsController* character_ik_controller() { return nullptr; }
    virtual ICollisionHitCallback* get_collision_hit_callback() { return nullptr; }
    virtual void set_collision_hit_callback(ICollisionHitCallback* cc) { ; }
    virtual void enable_notificate() { ; }
public:
    virtual void PHGetLinearVell(Fvector& velocity);
    virtual void PHSetLinearVell(Fvector& velocity);
    virtual void PHSetMaterial(LPCSTR m);
    virtual void PHSetMaterial(u16 m);
    void PHSaveState(NET_Packet& P);
    void PHLoadState(IReader& P);
    // The bones the object shows, from the base game's record of it and what is kept beside that.
    void LoadBonesVisible(IKinematics& model, u64 saved);
    virtual f32 GetMass();
    virtual void PHHit(SHit& H);
    virtual void Hit(SHit* pHDS);
    ///////////////////////////////////////////////////////////////////////
    virtual u16 PHGetSyncItemsNumber();
    virtual CPHSynchronize* PHGetSyncItem(u16 item);
    virtual float EffectiveGravity();
    ///////////////////////////////////////////////////////////////
    virtual void create_physic_shell();
    virtual void activate_physic_shell();
    virtual void setup_physic_shell();
    virtual void deactivate_physics_shell();

    virtual void net_Destroy();
    virtual bool net_Spawn(CSE_Abstract* DC);
    virtual void save(NET_Packet& output_packet);
    virtual void load(IReader& input_packet);
    void init();

    virtual void OnChangeVisual();
    //для наследования CParticlesPlayer
    virtual void UpdateCL();
    void correct_spawn_pos();

private:
    // What was last found out of its look (CanBeCarried).
    mutable shared_str m_judged_look;
    mutable bool m_look_carried{};

protected:
    virtual bool has_shell_collision_place(const CPhysicsShellHolder* obj) const;
    virtual void on_child_shell_activate(CPhysicsShellHolder* obj);

public:
    virtual bool register_schedule() const;
    // The player may drag it: its look is among those that are carried, and nothing of its body is fixed.
    [[nodiscard]] bool CanBeCarried() const;

public:
    virtual void on_physics_disable();

private: // IPhysicsShellHolder
    virtual Fmatrix& ObjectXFORM();
    virtual Fvector& ObjectPosition();
    virtual LPCSTR ObjectName() const;
    virtual LPCSTR ObjectNameVisual() const;
    virtual LPCSTR ObjectNameSect() const;
    virtual bool ObjectGetDestroy() const;
    virtual ICollisionHitCallback* ObjectGetCollisionHitCallback();
    virtual u16 ObjectID() const;
    virtual IGameObject* IObject(); //--#SM+#--
    virtual ICollisionForm* ObjectCollisionModel();
    virtual IKinematics* ObjectKinematics();
    virtual IDamageSource* ObjectCastIDamageSource();
    virtual void ObjectProcessingDeactivate();
    virtual void ObjectProcessingActivate();
    virtual void ObjectSpatialMove();
    virtual CPhysicsShell*& ObjectPPhysicsShell();
    virtual bool has_parent_object();
    virtual IPHCapture* PHCapture();
    virtual bool IsInventoryItem();
    virtual bool IsActor();
    virtual bool IsCollideWithBullets(); //--#SM+#--
    virtual void HideAllWeapons(bool hide);
    virtual CPHSoundPlayer* ObjectPhSoundPlayer() { return ph_sound_player(); }
    virtual ICollisionDamageReceiver* ObjectPhCollisionDamageReceiver();
    virtual void BonceDamagerCallback(float& damage_factor);
#ifdef DEBUG
    virtual std::string dump(EDumpType type) const;
#endif
};
