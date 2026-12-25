#pragma once

//#if 0

#include "object/Entity.h"

#include "xrPhysics/PhysicsShell.h"
#include "xrPhysics/PHUpdateObject.h"
#include "object/script_entity.h"
#include "place/CarLights.h"

#include "base/parts/object_kind.h"
#include "object/seats/Seat.h"
#include "object/seats/Turrets.h"
#include "item/inventory_holder.h"
#include "object/PHSkeleton.h"
#include "place/DamagableItem.h"
#include "object/PHCollisionDamageReceiver.h"
#include "place/CarDamageParticles.h"
#include "alife/xrServer_Objects_ALife.h"
#include "base/hit_immunity.h"
#include "item/Explosive.h"
#include "object/PHDestroyable.h"
#include "item/DelayedActionFuse.h"
#include "object/vehicles/Chassis.h"
#include "object/BlastWave.h"
#include "object/GameObject.h"
#include "object/PhysicsShellHolder.h"
#include "xrCDB/xr_collide_defs.h"

class CEntityAlive;
class CParticlesObject;
class CParticlesPlayer;
class CSE_Abstract;
class CScriptGameObject;
class ICollisionDamageReceiver;
struct ControlIntent;
struct GameEvent;
struct SHit;
struct SeatDef;
struct SeatDrive;
namespace combat { struct BlastSource; }

// refs
class CActor;
class CInventory;
class CSE_PHSkeleton;
// defs

#ifdef DEBUG
#include "xrEngine/StatGraph.h"
#include "base/PHDebug.h"
#endif

class CScriptEntityAction;
class car_memory;

class CCar : public WithParts<CEntity, Parts::Seats, Parts::Chassis, Parts::Turrets>,
             public CScriptEntity,
             public CPHUpdateObject,
             public SeatHost,
             public CPHSkeleton,
             public CDamagableItem,
             public CPHDestroyable,
             public CPHCollisionDamageReceiver,
             public CHitImmunity,
             public CExplosive,
             public CDelayedActionFuse,
             public IInventoryHolder
{
private:
    collide::rq_results RQR;

#ifdef DEBUG
    CFunctionGraph m_dbg_power_rpm;
    CFunctionGraph m_dbg_torque_rpm;
    CStatGraph* m_dbg_dynamic_plot;
    bool b_plots;
    float DbgTorque(float turns) { return chassis().train()->torque_at(turns); }
    float DbgPower(float turns) { return chassis().train()->power_at(turns); }
    void InitDebug();
    void DbgSheduleUpdate();
    void DbgUbdateCl();
    void DbgCreatePlots();
    void DBgClearPlots();
#endif
    bool CanRemoveObject() override;
    ////////////////////////////////////////////////////////////////////////
    static BONE_P_MAP bone_map; // interface for PhysicsShell
    void PhDataUpdate(float step) override;
    void PhTune(float step) override;
    /////////////////////////////////////////////////////////////////////////
    void ApplyDamage(u16 level) override;
    float Health() override { return GetfHealth(); }
    void ChangeCondition(float fDeltaCondition) override;
    void StartTimerEffects() override{};
    //////////////////////////////////////////////////////////////////////////////////////////////////////////////
    CPhysicsShellHolder* PPhysicsShellHolder() override { return static_cast<CPhysicsShellHolder*>(this); }
    ICollisionDamageReceiver* PHCollisionDamageReceiver() override { return this; }
    ////////////////////////////////////////////////////////////////////////
    CCarDamageParticles m_damage_particles;
    ///////////////////////////////////////////////////////////////////////
public:
    Fmatrix m_root_transform;

    u16 m_driver_anim_type;

    bool b_exploded;
    bool m_has_blast{}; // the model says how it explodes; without that a car that is destroyed stands there

    struct SWheel : public CDamagableHealthItem
    {
        using inherited = CDamagableHealthItem;
        u16 bone_id;
        CPhysicsJoint* joint;
        CCar* car;

        void Init();
        void RestoreNetState(const CSE_ALifeCar::SWheelState& a_state);
        void SaveNetState(NET_Packet& P);
        void ApplyDamage(u16 level) override;
        SWheel(CCar* acar, u16 bone) : bone_id(bone), joint(nullptr), car(acar) {}
    };

    struct SExhaust
    {
        u16 bone_id;
        Fmatrix transform;
        CParticlesObject* p_pgobject;
        CPhysicsElement* pelement;
        CCar* pcar;
        void Init();
        void Play();
        void Stop();
        void Update();
        void Clear();
        SExhaust(CCar* acar)
        {
            bone_id = BI_NONE;
            pcar = acar;
            p_pgobject = nullptr;
            pelement = nullptr;
        }
        ~SExhaust();
    };

    struct SDoor;
    struct SDoor : public CDamagableHealthItem
    {
        using inherited = CDamagableHealthItem;
        u16 bone_id;
        CCar* pcar;
        bool update;
        CPhysicsJoint* joint;
        float torque;
        float a_vel;
        float pos_open;
        float opened_angle;
        float closed_angle;
        u32 open_time;
        struct SDoorway
        {
            Fvector2 door_plane_ext;
            _vector2<int> door_plane_axes;
            SDoor* door;
            SDoorway();
            void SPass();
            void Init(SDoor* adoor);
            void Trace(const Fvector& point, const Fvector& dir);
        };
        Fvector2 door_plane_ext;
        _vector2<int> door_plane_axes;
        Fvector door_dir_in_door;
        Fmatrix closed_door_form_in_object;
        void Use();
        void Switch();
        void Init();
        void Open();
        void Close();
        void Break();
        void ApplyDamage(u16 level) override;
        void Update();
        float GetAngle();
        bool CanEnter(const Fvector& pos, const Fvector& dir, const Fvector& foot_pos);
        bool IsInArea(const Fvector& pos, const Fvector& dir);
        bool IsFront(const Fvector& pos, const Fvector& dir);
        bool CanExit(const Fvector& pos, const Fvector& dir);
        bool TestPass(const Fvector& pos, const Fvector& dir);
        void GetExitPosition(Fvector& pos);
        void ApplyOpenTorque();
        void ApplyTorque(float atorque, float aa_vel);
        void ApplyCloseTorque();
        void NeutralTorque(float atorque);
        void ClosingToClosed();
        void ClosedToOpening();
        void PlaceInUpdate();
        void RemoveFromUpdate();
        void SaveNetState(NET_Packet& P);
        void RestoreNetState(const CSE_ALifeCar::SDoorState& a_state);
        void SetDefaultNetState();
        enum eState
        {
            opening,
            closing,
            opened,
            closed,
            broken
        };
        eState state;
        SDoor(CCar* acar)
            : update(false), pos_open(0),
              opened_angle(0), closed_angle(0),
              open_time(0)
        {
            bone_id = BI_NONE;
            pcar = acar;
            joint = nullptr;
            state = closed;
            torque = 500.f;
            a_vel = M_PI;
        }
    };

private:
    using inherited = CEntity;

private:
    bool m_carries{}; // somebody sits in it

    ////////////////////////////////////////////////////
    friend struct SWheel;
    friend struct SDoor;

    xr_map<u16, SWheel> m_wheels_map;
    xr_vector<SExhaust> m_exhausts;
    shared_str m_exhaust_particles;
    bool m_exhausts_play{};
    xr_map<u16, SDoor> m_doors;
    xr_vector<SDoor*> m_doors_update;
    float m_doors_torque_factor;
    CCarLights m_lights;

    [[nodiscard]] Parts::Chassis& chassis() const { return *part<Parts::Chassis>(); }
    // The first of its weapons, or null.
    [[nodiscard]] TurretGun* turret() const { return part<Parts::Turrets>()->first(); }

public:
    // The engine and the hand brake, for scripts.
    void StartEngine() { chassis().start_engine(); }
    void StopEngine() { chassis().stop_engine(); }
    void HandBreak() { chassis().hand_brake(true); }
    void ReleaseHandBreak() { chassis().hand_brake(false); }

    float EffectiveGravity() override;
    float AntiGravityAccel();
    float GravityFactorImpulse();
    void ParseDefinitions();
    // The user data of its model when that has the section, or null.
    [[nodiscard]] CInifile* of_model(pcstr section) const;
    void CreateSkeleton(CSE_Abstract* po); // creates m_pPhysicsShell
    void Init();

    void UpdateExhausts();
    void ClearExhausts();
public:
    void CarExplode();
    /***** added by Ray Twitty (aka Shadows) START *****/
    float GetfFuel();
    void SetfFuel(float fuel);

    float GetfFuelTank();
    void SetfFuelTank(float fuel_tank);

    float GetfFuelConsumption();
    void SetfFuelConsumption	(float fuel_consumption);

    void ChangefFuel	(float fuel);
    void ChangefHealth(float health);

    void PlayDamageParticles()
    {
        m_damage_particles.Play1(this);
        m_damage_particles.Play2(this);
    }

    void StopDamageParticles	()
    {
        m_damage_particles.Stop1(this);
        m_damage_particles.Stop2(this);
    }

    bool isActiveEngine	();

    float GetRPM();
    void SetRPM(float val);
    /***** added by Ray Twitty (aka Shadows) END *****/

private:
    // The door he looks at is opened or shut; false: he looks at none, or at a broken one.
    bool use_door(const SeatLook& look, bool from_outside);
    // The nearest one, and where one stands at it; null: the car has none.
    SDoor* door_by(const Fvector& point, Fvector& place);
    void shut_doors();

    void Hit(SHit* pHDS) override;
    void Die(IGameObject* who) override;
    void PHHit(SHit& H) override;
    bool WheelHit(float P, s16 element, ALife::EHitType hit_type);
    bool DoorHit(float P, s16 element, ALife::EHitType hit_type);

public:
    void GetVelocity(Fvector& vel) { m_pPhysicsShell->get_LinearVel(vel); }

    // SeatHost
    void describe_seat(SeatDef& seat, u16 index) const override;
    bool drive_of(SeatDrive& drive) const override;
    bool holds_together() const override;
    [[nodiscard]] float reach() const override;
    bool opens(const SeatLook& look) override;
    bool lets_out(const Seat& seat, const SeatLook& look, xr_vector<Fvector>& exits) override;
    bool opens_way(const Seat& seat) override;
    void places_by(const Seat& seat, xr_vector<Fvector>& places) override;
    void seat_taken(Seat& seat) override;
    void seat_left(Seat& seat, CEntityAlive& who) override;
    void operate(Seat& seat, const ControlIntent& intent) override;
    bool goes_with_player() const override { return true; }

    bool is_Door(u16 id, xr_map<u16, SDoor>::iterator& i);
    bool is_Door(u16 id);
    bool DoorOpen(u16 id);
    bool DoorClose(u16 id);
    bool DoorUse(u16 id);
    bool DoorSwitch(u16 id);
    // Core events
    IFactoryObject* _construct() override;
    void Load(LPCSTR section) override;
    bool net_Spawn(CSE_Abstract* DC) override;
    void net_Destroy() override;
    void UpdateCL() override;

    void shedule_Update(u32 dt) override;
    bool bfAssignMovement(CScriptEntityAction* tpEntityAction) override;
    bool bfAssignObject(CScriptEntityAction* tpEntityAction) override;

    // Network
    void net_Export(NET_Packet& P) override; // export to server
    bool UsedAI_Locations() override;

    void OnEvent(const GameEvent& event) override;
    void OnAfterExplosion() override;
    void OnBeforeExplosion() override;
    combat::BlastSource ExplosionSource() override { return BlastFromBoxOf(*this); }
    void ActivateExplosionBox(const Fvector& size, Fvector& in_out_pos) override{};
    void ResetScriptData(void* P = nullptr) override;

    bool HasWeapon();
    bool WpnCanHit();
    float FireDirDiff();
    bool isObjectVisible(CScriptGameObject* O);
    Fvector CurrentVel();
    virtual float GetfHealth() const { return CEntity::GetfHealth(); };
    virtual float SetfHealth(float value) { return CEntity::SetfHealth(value); };
    // Hits
    void HitSignal(
        float /**HitAmount**/, Fvector& /**local_dir**/, IGameObject* /**who**/, s16 /**element**/) override{};
    void HitImpulse(float /**amount**/, Fvector& /**vWorldDir**/, Fvector& /**vLocalDir**/) override{};
    u16 Initiator() override;
    // HUD
    void OnHUDDraw(SceneParts& hands) override;

    void SetExplodeTime(u32 et);
    u32 ExplodeTime();
    // Inventory for the car
    CInventory* GetInventory() { return inventory; }
    CGameObject& holder_object() override { return *this; }
    float MaxCarryWeight() const override;
    void VisualUpdate();

protected:
    void SpawnInitPhysics(CSE_Abstract* D) override;
    void net_Save(NET_Packet& P) override;
    bool net_SaveRelevant() override;
    void SaveNetState(NET_Packet& P) override;
    void RestoreNetState(CSE_PHSkeleton* po) override;
    void SetDefaultNetState(CSE_PHSkeleton* po);

    virtual bool IsHudModeNow() { return false; };
public:
    CCar();
    ~CCar() override;

public:
    CEntity* cast_entity() override { return this; }
private:
    // The bones a key of its description lists.
    [[nodiscard]] xr_vector<u16> bones_of(pcstr key) const;

    // Inventory for the car
    CInventory* inventory;

    void reinit() override;
    void reload(LPCSTR section) override;
    CGameObject* cast_game_object() override { return this; }
    CExplosive* cast_explosive() override { return this; }
    CPhysicsShellHolder* cast_physics_shell_holder() override { return this; }
    CParticlesPlayer* cast_particles_player() override { return this; }
    CScriptEntity* cast_script_entity() override { return this; }
    IDamageSource* cast_IDamageSource() override { return this; }
private:
    car_memory* m_memory;

    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject, SeatHost);
};
