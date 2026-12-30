#include "object/character_hit_animations.h"
#include "object/character_shell_control.h"
#include "object/death_anims.h"
#include "base/Hit.h"
#include "object/PHDestroyable.h"
#include "object/PHSkeleton.h"
#include "object/PHSoundPlayer.h"
#include "object/PhysicsShellHolder.h"
#include "xrEngine/ObjectRef.h"

class CEntityAlive;
class CPHSynchronize;
class CSE_Abstract;

#ifndef CHARACTER_PHYSICS_SUPPORT
#define CHARACTER_PHYSICS_SUPPORT

#include "base/alife_space.h"
#include "xrEngine/ObjectRef.h"
#include "object/PHSkeleton.h"
#include "object/entity_alive.h"
#include "object/PHSoundPlayer.h"
#include "object/PHDestroyable.h"
#include "object/character_hit_animations.h"
#include "object/death_anims.h"
#include "object/character_shell_control.h"
#include "object/animation_utils.h"
#include "object/dying_muscles.h"
#include "object/hit_springs.h"
class CPhysicsShell;
class CPHMovementControl;
class CIKLimbsController;
class interactive_motion;
class interactive_animation;
class physics_shell_animated;
class IPhysicsGeometry;
class CPhysicsElement;

class CCharacterPhysicsSupport : public CPHSkeleton, public CPHDestroyable
{
public:
    enum EType
    {
        etActor,
        etStalker,
        etBitting
    };

    enum EState
    {
        esDead,
        esAlive,
        esRemoved
    };

private:
    EType m_eType;
    EState m_eState{ esAlive };
    Flags8 m_flags;
    enum Fags
    {
        fl_death_anim_on = 1 << 0,
        fl_skeleton_in_shell = 1 << 1,
        fl_specific_bonce_demager = 1 << 2,
        fl_block_hit = 1 << 3,
        fl_use_hit_anims = 1 << 4
    };

    struct animation_movement_state
    {
        bool active;
        bool character_exist;
        void init()
        {
            active = false;
            character_exist = false;
        }
        animation_movement_state() { init(); }
    } anim_mov_state;

    CEntityAlive& m_EntityAlife;
    Fmatrix& mXFORM;
    CPhysicsShell*& m_pPhysicsShell;
    CPhysicsShell* m_physics_skeleton{};
    CPHMovementControl* m_PhysicMovementControl;
    CPHSoundPlayer m_ph_sound_player;
    CIKLimbsController* m_ik_controller{};
    ICollisionHitCallback* m_collision_hit_callback{};
    character_hit_animation_controller m_hit_animations;
    death_anims m_death_anims;
    float m_BonceDamageFactor{1.0f};
    interactive_motion* m_interactive_motion{};
    character_shell_control m_character_shell_control;
    dying_muscles m_dying;
    hit_springs m_hit_springs;
    interactive_animation* m_interactive_animation{};
    physics_shell_animated* m_physics_shell_animated{};
    xr_vector<IPhysicsGeometry*> m_weapon_geometry;
    // The bones between the weapon and the body that carries it do not move.
    struct weapon_bone_fix
    {
        u16 bone;
        poses::LayerId layer;
    };
    xr_vector<weapon_bone_fix> m_weapon_bone_fixes;
    CPhysicsElement* m_weapon_attach_bone{};
    ObjectRef<CPhysicsShellHolder> m_active_item_obj;
    SHit m_sv_hit;
    ObjectRef<IGameObject> m_sv_hit_by; // a hit of one that is gone is no hit to die of
    u32 m_hit_valide_time{ u32(-1) };
    u32 m_physics_shell_animated_time_destroy{ u32(-1) };

public:
    EType Type() { return m_eType; }
private:
    EState STate() { return m_eState; }
    void SetState(EState astate) { m_eState = astate; }
    IC bool isDead() { return m_eState == esDead; }
    IC bool isAlive() { return !m_pPhysicsShell; }
protected:
    virtual void SpawnInitPhysics(CSE_Abstract* D);
    virtual CPhysicsShellHolder* PPhysicsShellHolder() { return m_EntityAlife.PhysicsShellHolder(); }
    virtual bool CanRemoveObject();

public:
    // The wounds of a blade; none when nothing of him bleeds.
    gore::Stabs* stabs();
    IC CPHMovementControl* movement() { return m_PhysicMovementControl; }
    IC const CPHMovementControl* movement() const { return m_PhysicMovementControl; }
    IC CPHSoundPlayer* ph_sound_player() { return &m_ph_sound_player; }
    IC CIKLimbsController* ik_controller() { return m_ik_controller; }
    bool is_interactive_motion();
    bool can_drop_active_weapon();
    void SetRemoved();
    bool IsRemoved() { return m_eState == esRemoved; }
    bool IsSpecificDamager() { return !!m_flags.test(fl_specific_bonce_demager); }
    float BonceDamageFactor() { return m_BonceDamageFactor; }
    void set_movement_position(const Fvector& pos);
    void ForceTransform(const Fmatrix& m);
    void set_use_hit_anims(bool v) { m_flags.set(fl_use_hit_anims, (BOOL)v); }
    //////////////////base hierarchi methods///////////////////////////////////////////////////
    void CreateCharacterSafe();
    void CreateCharacter();
    bool CollisionCorrectObjPos();

    void in_UpdateCL();
    void in_shedule_Update(u32 DT);
    void in_NetSpawn(CSE_Abstract* e);
    void in_NetDestroy();
    void destroy_imotion();
    void in_Load(LPCSTR section);
    void in_Hit(SHit& H, bool is_killing = false);
    // The force of a blow, whether or not it hurts: what a dead body has borne tears it apart (gore.h).
    void Strain(const SHit& hit);
    void in_NetSave(NET_Packet& P);
    void in_ChangeVisual();
    void in_Die();
    void on_create_anim_mov_ctrl();
    void on_destroy_anim_mov_ctrl();
    void PHGetLinearVell(Fvector& velocity);
    ICollisionHitCallback* get_collision_hit_callback();
    void set_collision_hit_callback(ICollisionHitCallback* cc);
    void run_interactive(const BlendRef& B);
    void update_interactive_anims();
    IC physics_shell_animated* animation_collision() { return m_physics_shell_animated; }
    IC const physics_shell_animated* animation_collision() const { return m_physics_shell_animated; }
    void create_animation_collision();
    void destroy_animation_collision();
    u16 PHGetSyncItemsNumber();
    CPHSynchronize* PHGetSyncItem(u16 item);

private:
    void update_animation_collision();

public:
    bool has_shell_collision_place(const CPhysicsShellHolder* obj) const;
    virtual void on_child_shell_activate(CPhysicsShellHolder* obj);
    /////////////////////////////////////////////////////////////////
    CCharacterPhysicsSupport& operator=(CCharacterPhysicsSupport& /**asup**/)
        = delete;
    CCharacterPhysicsSupport(EType atype, CEntityAlive* aentity);
    virtual ~CCharacterPhysicsSupport();

private:
    void CreateSkeleton(CPhysicsShell*& pShell);

    void ActivateShell(IGameObject* who);
    void CreateShell(IGameObject* who, Fvector& dp, Fvector& velocity);
    void AddActiveWeaponCollision();
    void RemoveActiveWeaponCollision();
    void ComeApart();
    void FallOn(); // a motion of death is over or ran into something: the body falls on out of it
    // Whether the weapon is in a hand that hangs on the bone; the hand opens.
    bool LetsWeaponGo(u16 bone);
    void bone_chain_disable(u16 bone, u16 r_bone, IKinematics& K);
    void bone_fix_clear();
    void EndActivateFreeShell(
        IGameObject* who, const Fvector& inital_entity_position, const Fvector& dp, const Fvector& velocity);
    void KillHit(SHit& H);
    static void DeathAnimCallback(CBlend* B);
    void CreateIKController();
    void DestroyIKController();
    bool CollisionCorrectObjPos(const Fvector& start_from, bool character_create = false);

    // Its body leans under a blow: nothing but its own will moves it, and it stands.
    [[nodiscard]] bool gives_way() const;
    // The pose and the motions its body will fall out of. Without a hit it dies of no wound.
    void look_at_death(const SHit* hit);

    // It holds on to a wall or is in the air by itself: no floor bears it, and dead it falls.
    [[nodiscard]] bool off_ground() const;

    void FlyTo(const Fvector& disp);
    IC void UpdateDeathAnims();
    IC bool DoCharacterShellCollide();
    void SpawnCharacterCreate();
};
#endif // CHARACTER_PHYSICS_SUPPORT
