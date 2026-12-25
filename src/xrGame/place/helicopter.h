#pragma once

#include "object/MountedGun.h"
#include "item/RocketLauncher.h"
#include "object/Entity.h"
#include "object/PHSkeleton.h"
#include "base/hit_immunity.h"
#include "xrAICore/Navigation/PatrolPath/patrol_path.h"
#include "object/PHDestroyable.h"
#include "item/Explosive.h"
#include "object/light_fixture.h"
#include "creature/flight.h"
#include "xrSound/SoundEvent.h"
#include "object/BlastWave.h"
#include "object/BoneMount.h"
#include "object/GameObject.h"
#include "object/HudSound.h"
#include "object/PhysicsShellHolder.h"

class CParticlesObject;
class CSE_Abstract;
struct GameEvent;
struct SHit;
namespace combat { struct BlastSource; }
namespace combat { struct Line; }

class CScriptGameObject;
class CHelicopter;

enum EHeliHuntState
{
    eEnemyNone,
    eEnemyPoint,
    eEnemyEntity
};
struct SHeliEnemy
{
    EHeliHuntState type;
    Fvector destEnemyPos;
    u16 destEnemyID;
    float fire_trail_length_curr;
    float fire_trail_length_des;
    bool bUseFireTrail;
    float fStartFireTime;
    void reinit();
    void Update();
    void save(NET_Packet& output_packet);
    void load(IReader& input_packet);
    void Load(LPCSTR section);
};

enum EHeliBodyState
{
    eBodyByPath,
    eBodyToPoint
};
struct SHeliBodyState
{
    EHeliBodyState type;
    bool b_looking_at_point;
    Fvector looking_point;

    explicit SHeliBodyState(CFlight& flight) : m_flight(flight) {}

    void Load(LPCSTR section);
    void reinit(const Fmatrix& place);
    void LookAtPoint(Fvector point, bool do_it);

    void save(NET_Packet& output_packet);
    void load(IReader& input_packet);

private:
    CFlight& m_flight;
};

enum EHeilMovementState
{
    eMovNone,
    eMovToPoint,
    eMovPatrolPath,
    eMovRoundPath,
    eMovLanding,
    eMovTakeOff
};
// Where it is sent. What tells of its motion goes into a save with it.
struct SHeliMovementState
{
    EHeilMovementState type;
    Fvector desiredPoint;
    float onPointRangeDist;
    float speedInDestPoint;

    SHeliMovementState(CHelicopter& owner, CFlight& flight) : m_owner(owner), m_flight(flight) {}

    void Load(LPCSTR section);
    void reinit(const Fmatrix& place);
    // A frame: the points it has come to are passed, and it flies on to the next.
    void Update();

    void SetDestPosition(const Fvector& pos);
    void goPatrolByPatrolPath(LPCSTR path_name, int start_idx);
    // Told again while it goes round, it turns about.
    void goByRoundPath(const Fvector& center, float radius, bool clockwise);

    float GetDistanceToDestPosition() const;
    float GetSpeedInDestPoint() const;
    float GetSafeAltitude() const;

    void save(NET_Packet& output_packet);
    void load(IReader& input_packet);

private:
    CHelicopter& m_owner;
    CFlight& m_flight;
    u32 m_orders{};
    float m_safe_altitude_add;

    shared_str m_patrol_name;
    int m_patrol_begins;
    const CPatrolPath* m_patrol;
    const CPatrolPath::CVertex* m_patrol_vertex;

    Fvector m_round_center;
    float m_round_radius;
    bool m_round_reverse;
    xr_vector<Fvector> m_round;
    u32 m_round_at{}; // the point it flies to
    bool m_round_enters{}; // it comes to its first point and stops there

    bool AlreadyOnPoint() const;
    void PassPoint();
    bool BuildRound(const Fvector& center, float radius, bool clockwise);
};

class CHelicopter : public CEntity,
                    public CMountedGun,
                    public CRocketLauncher,
                    public CPHSkeleton,
                    public CPHDestroyable,
                    public CHitImmunity,
                    public CExplosive
#ifdef DEBUG
                    ,
                    public pureRender
#endif

{
    using inherited = CEntity;
    using inheritedGun = CMountedGun;

public:
    enum EHeliState
    {
        eAlive = u32(0),
        eDead,
        eForce = u32(-1)
    };

    // heli weapons
    bool m_use_rocket_on_attack;
    bool m_use_mgun_on_attack;
    float m_min_rocket_dist, m_max_rocket_dist;
    float m_min_mgun_dist, m_max_mgun_dist;
    u32 m_time_between_rocket_attack;
    bool m_syncronize_rocket;
    float m_barrel_dir_tolerance;
    HUD_SOUND_ITEM m_sndShotRocket;

    CTurretMount m_mount;
    // Where the rockets hang: the left one and the right one.
    CBoneMount m_rocket_pods[2];
    u16 m_last_launched_rocket;
    u32 m_last_rocket_attack;

    shared_str m_sRocketSection;
    // The gun fires for `m_fire_time` seconds and is silent for `m_no_fire_time`; without either of them it never stops.
    float m_fire_time{};
    float m_no_fire_time{};
    float m_burst_time{}; // since the burst or the silence began
    bool m_burst{};
    // How far from the end of its trail a bullet may strike, in metres.
    float m_fire_trace_width{};

    // Of the gun with a trail, in radians.
    float m_trail_dispersion{};

    void startRocket(u16 idx);

    // CMountedGun
    void MGunFireStart();
    void MGunFireEnd();
    bool MGunBurst(float dt);
    combat::Line GunLine() override;
    void Shoot(const combat::Line& line) override;

    void UpdateWeapons();

    bool m_flame_started;
    bool m_ready_explode;
    bool m_exploded;
    bool m_dead;

protected:
    SHeliEnemy m_enemy;
    CFlight m_flight;
    SHeliBodyState m_body{m_flight};
    SHeliMovementState m_movement{*this, m_flight};

    // on death...
    Fvector m_death_ang_vel;
    float m_death_lin_vel_k;
    shared_str m_death_bones_to_hide;

    //////////////////////////////////////////////////

    // sound, light, particles...
    SoundEvent m_engineSound;
    FlightNumbers m_engine_numbers;
    ref_sound m_brokenSound;
    ref_sound m_explosionSound;
    LightFixture m_searchlight;
    u16 m_smoke_bone;
    shared_str m_smoke_particle;
    CParticlesObject* m_pParticle;
    Fmatrix m_particleXFORM;

public:
    void StartFlame();

protected:
    void UpdateHeliParticles();

public:
    void DieHelicopter();
    void TurnLighting(bool bOn);
    bool LightStarted() const { return m_searchlight.burns(); }
    void TurnEngineSound(bool bOn);

protected:
    // explosive
    void OnAfterExplosion() override{};
    combat::BlastSource ExplosionSource() override { return BlastFromBoxOf(*this); }
    void ActivateExplosionBox(const Fvector& size, Fvector& in_out_pos) override{};
    // general
    EHeliState m_curState;

    xr_map<s16, float> m_hitBones;
    using bonesIt = xr_map<s16, float>::iterator;
    void UpdateState();

    // The air under the rotor: its radius, the height over the ground and when that was measured.
    float m_rotor_radius{};
    float m_rotor_height{};
    float m_rotor_stamp{-1.f};
    void UpdateRotorWash();

public:
    void ExplodeHelicopter();
    void PlayExplosionSound();

    CHelicopter();
    ~CHelicopter() override;

    CHelicopter::EHeliState state() { return m_curState; };
    int state_script() { return m_curState; };
    void setState(CHelicopter::EHeliState s);
    void setState_script(u32 s) { setState((CHelicopter::EHeliState)s); };
    void init();
    void reinit() override;

    void Load(LPCSTR section) override;
    void reload(LPCSTR section) override;

    bool net_Spawn(CSE_Abstract* DC) override;
    void net_Destroy() override;
    void net_Export(NET_Packet& P) override{};
    void save(NET_Packet& output_packet) override;
    void load(IReader& input_packet) override;

    void SpawnInitPhysics(CSE_Abstract* D) override;
    CPhysicsShellHolder* PPhysicsShellHolder() override { return PhysicsShellHolder(); }
    void net_Save(NET_Packet& P) override;
    bool net_SaveRelevant() override
    {
        return (inherited::net_SaveRelevant() && BOOL(PPhysicsShell() != nullptr)) || m_exploded;
    };

    bool renderable_ShadowGenerate() override { return FALSE; }
    bool renderable_ShadowReceive() override { return TRUE; }
    void OnEvent(const GameEvent& event) override;
    void UpdateCL() override;
    void shedule_Update(u32 time_delta) override;

    void Hit(SHit* pHDS) override;
    void PHHit(SHit& H) override;
    // CEntity
    void HitSignal(float P, Fvector& local_dir, IGameObject* who, s16 element) override { ; }
    void HitImpulse(float P, Fvector& vWorldDir, Fvector& vLocalDir) override { ; }
    CGameObject* cast_game_object() override { return this; }
    CExplosive* cast_explosive() override { return this; }
    CPHSkeleton* PHSkeleton() override { return this; }
public:
    // for scripting
    bool isVisible(CScriptGameObject* O);
    bool isObjectVisible(IGameObject* O);
    bool isOnAttack() { return m_enemy.type != eEnemyNone; }
    void goPatrolByPatrolPath(LPCSTR path_name, int start_idx);
    void goByRoundPath(Fvector center, float radius, bool clockwise);
    void LookAtPoint(Fvector point, bool do_it);
    void SetDestPosition(Fvector* pos);
    float GetDistanceToDestPosition();

    void SetSpeedInDestPoint(float sp);
    float GetSpeedInDestPoint(float sp);

    void SetOnPointRangeDist(float d);
    float GetOnPointRangeDist();

    float GetCurrVelocity();
    float GetMaxVelocity();
    void SetMaxVelocity(float v);
    //////////////////////Start By JoHnY///////////////////////
    void SetLinearAcc(float LAcc_fw, float LAcc_bw);
    //////////////////////End By JoHnY/////////////////////////
    Fvector GetCurrVelocityVec();
    void SetBarrelDirTolerance(float val) { m_barrel_dir_tolerance = val; };
    void SetEnemy(CScriptGameObject* e);
    void SetEnemy(Fvector* pos);
    void UnSetEnemy();
    void SetFireTrailLength(float val);
    bool UseFireTrail();
    void UseFireTrail(bool val);

    float GetRealAltitude();

    int GetMovementState();
    int GetHuntState();
    int GetBodyState();

    IFactoryObject* _construct() override;
    float GetSafeAltitude() { return m_movement.GetSafeAltitude(); };
    float GetHeliHealth() const { return inherited::GetfHealth(); }
    float SetHeliHealth(float value) { return inherited::SetfHealth(value); }
#ifdef DEBUG
public:
    void OnRender() override;
#endif

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};
