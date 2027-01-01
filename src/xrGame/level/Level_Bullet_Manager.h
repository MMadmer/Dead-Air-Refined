// Level_Bullet_Manager.h:  для обеспечения полета пули по траектории
//							все пули и осколки передаются сюда
//////////////////////////////////////////////////////////////////////

#pragma once

#include "level/Tracer.h"
#include "xrCDB/xrCDB.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrCommon/xr_deque.h"
#include "xrCommon/xr_vector.h"
#include "xrCore/BoneSet.h"
#include "xrSound/Sound.h"
#include "xrCore/AnyButLast.h"
#include "base/combat/Ballistics.h"
#include "base/combat/Behind.h"
#include "base/combat/Volley.h"
#include "level/script_bullets.h"
#include "xrCore/Tuning.h"

// configs\engine\bullet_traces.ltx
struct BulletWake
{
    float shivers, shiver_within, shiver_strength;

    void Read(const Tuning::Section& in)
    {
        in(shivers, "shivers");
        in(shiver_within, "shiver_within");
        in(shiver_strength, "shiver_strength");
    }
};
inline const Tuning::Table<BulletWake> g_bullet_wake{"engine_bullet_wake"};

class CCartridge;

// What a shot is from the muzzle to the end: what the thing it strikes is told of it.
struct SShot
{
    u32 id{};
    u32 volley{}; // the first bullet of those that left with it
    u32 script{}; // the number of the shot a script asked for, 0 for every other
    u16 parent_id{}; // who fired
    u16 weapon_id{};
    u16 material_idx{};
    u8 color_id{};
    bool tracer{};
    bool explosive{};
    bool dust{ true }; // the particles of the material it hits
    bool aimed{}; // the first one after the weapon has been silent for long enough
    ALife::EHitType hit_type{};
    float power{};
    float impulse{};
    float wallmark_size{};
};

// A bullet in flight. Between CommitRenderSet and CommitEvents it belongs to the job that flies it.
struct SBullet
{
    SShot shot;
    combat::Bullet bullet;
    // Since the muzzle or the last contact.
    combat::Flight flight;
    // Its own: what becomes of a bullet depends neither on the thread that flies it nor on the bullets beside it.
    RandomStream random;
    float time{}; // seconds into the flight
    float late{}; // by how much the shot left before the frame it was fired in, made up for by the first step

    Fvector position{};
    Fvector direction{};
    Fvector tracer_start{};
    float speed{};
    float max_speed{};
    float fly_dist{};
    float max_dist{};

    // Whether this bullet may hit the actor: its luck against the chance at the muzzle and at hit_probability_max_dist.
    float luck{};
    float near_chance{ 1.f };
    float far_chance{ 1.f };

    // The density of the water it goes through, 0 out of it, and the fly_dist it got into it at.
    float water{};
    float water_from{};

    // The body the bullet goes through and the parts of it that have taken their hit.
    BoneSet struck_parts;
    u16 struck_object{ u16(-1) };

    bool bounced{};
    bool whined{};
    // The last people it has flown past.
    u16 missed[4]{ u16(-1), u16(-1), u16(-1), u16(-1) };
    u8 missed_next{};

    bool ended{};
};

// What leaves one place at one moment: a bullet, the pellets of a load, the fragments of a blast.
struct SVolley
{
    Fvector position;
    const CCartridge& cartridge;
    float speed{};
    float power{};
    float impulse{};
    float max_dist{};
    u16 parent_id{}; // who fired
    u16 weapon_id{};
    ALife::EHitType hit_type{ ALife::eHitTypeFireWound };
    float air_resistance{ 1.f };
    u32 aimed{}; // how many of the first ones the aim was held for
    int number{}; // of the shot in the magazine
    float late{}; // by how many seconds the shot left before the end of the frame it is fired in (combat::FireClock::age)
    float shiver{ g_bullet_wake->shivers }; // how far along its way the plants shiver, at most
    bool dust{ true }; // the particles of the material they hit
    u32 script{}; // the number of the shot a script asked for
};

class CLevel;

// A straight part of the way a bullet flew within a frame.
struct BulletPiece
{
    Fvector from;
    Fvector to;
};

class CBulletManager
{
    friend CLevel;

    // A thing on the way of a bullet.
    struct SContact
    {
        IGameObject* object{}; // none: the level itself
        int element{ -1 }; // its bone, or the triangle of the level
        float distance{};
    };

    // Somebody a bullet flies past or into, by the sphere around him.
    struct SPassed
    {
        u16 id{};
        bool actor{};
        float distance{};
    };

    struct SPassedList
    {
        SPassed people[16];
        u32 count{};
    };

    // What the test of an object is asked with.
    struct SObjectQuery
    {
        const CBulletManager& manager;
        const SBullet& bullet;
        SPassedList* passed;
        SContact contact;
    };

    // What a contact leaves behind for the game's thread.
    struct SImpact
    {
        SShot shot;
        Fvector from; // where the straight piece of the flight that ended here began
        Fvector direction;
        Fvector point;
        Fvector normal;
        float power;
        float impulse;
        float armor_piercing;
        int element;
        u16 object_id; // u16(-1): the level itself
        u16 material;
        combat::Outcome outcome;
    };

    struct SWhine
    {
        Fvector point;
        u32 volley;
        u16 parent_id;
        u16 person_id;
        ALife::EHitType hit_type;
    };

    // Somebody a bullet has flown past.
    struct SMiss
    {
        SWhine whine;
        Fvector direction;
        bool whines;
    };

    // What the bullets of a volley have in common.
    struct SLaunch
    {
        SBullet bullet;
        float shiver{}; // how far along its way the plants shiver, here and now
    };

    struct STracerPiece
    {
        Fvector head;
        Fvector tail;
        float speed;
        u16 parent_id;
        u8 color_id;
    };

    // What a block of bullets is flown with and what comes of it. Only the job knows of them; they stay for their storage.
    struct SLane
    {
        CDB::COLLIDER collider;
        collide::rq_results objects;

        xr_vector<SImpact> impacts;
        xr_vector<SMiss> misses;
        xr_vector<STracerPiece> tracers;
        xr_vector<BulletPiece> pieces;
    };

protected:
    xr_vector<ref_sound> m_WhineSounds;
    xr_vector<ref_sound> m_RicochetSounds;
    AnyButLast m_whine_takes, m_ricochet_takes;
    xr_vector<shared_str> m_ExplodeParticles;

    //список пуль находящихся в данный момент на уровне
    xr_vector<SBullet> m_Bullets;
    xr_vector<SImpact> m_Impacts;
    xr_vector<SWhine> m_Whines;
    // The ways of the bullets, written down for the small animals and only while there are any.
    xr_vector<BulletPiece> m_pieces;
    bool m_keep_pieces{};

    // How a volley's impacts and whines are shown together.
    xr_vector<combat::VolleyImpact> m_shown;
    combat::VolleyShow m_show;

    // The job writes the pieces of the next frame while this frame's are drawn.
    xr_vector<STracerPiece> m_tracer_pieces;
    xr_vector<STracerPiece> m_next_tracer_pieces;
    bool m_tracers_ready{};

    xr_deque<SLane> m_lanes;

    u32 m_next_id{};
    u32 m_seed{};
    ScriptBullets m_scripted;

    //отрисовка трассеров от пуль
    CTracer tracers;

    float m_fHPMaxDist;

    //константа G
    float m_fGravityConst;
    //сопротивление воздуха, процент, который отнимается от скорости
    //полета пули
    float m_fAirResistanceK;
    // cколько процентов энергии потеряет пуля при столкновении с материалом (при падении под прямым углом)
    float m_fCollisionEnergyMin;
    //сколькол процентов энергии устанется у пули при любом столкновении
    float m_fCollisionEnergyMax;

    //параметры отрисовки трассеров
    float m_fTracerWidth;
    float m_fTracerLengthMax;
    float m_fTracerLengthMin;

protected:
    SLaunch Prepare(const SVolley& volley);
    // Returns the way the bullet goes, a unit vector.
    Fvector Launch(const SLaunch& launch, const Fvector& direction, bool aimed);
    // The plants shiver once along the middle of a volley; `ways` is the sum of the ways its bullets go.
    void ShiverPlants(const SLaunch& launch, const Fvector& ways);

    // The flight of the bullets, run by the job: in blocks on many threads when there are many of them. What comes of it
    // stands in the order of the bullets either way.
    void UpdateWorkload();
    // Returns whether the bullet goes on.
    bool Fly(SLane& lane, SBullet& bullet, float dt) const;
    static void Restart(SBullet& bullet, const Fvector& position, const Fvector& direction, float speed);

    bool FirstContact(SLane& lane, SBullet& bullet, const combat::Chord& chord, SContact& contact) const;
    bool NearestObject(SLane& lane, const SBullet& bullet, const Fvector& start, const Fvector& direction, float range,
        SPassedList* passed, SContact& contact) const;
    static bool MayStrike(const collide::ray_defs& rd, IGameObject* object, void* params);
    static bool TakeObject(collide::rq_result& result, void* params);
    static void FlownPast(SLane& lane, SBullet& bullet, const Fvector& start, const Fvector& direction,
        const SPassedList& passed, const SContact* struck);

    // What becomes of the bullet; `left` is what is left of the frame, in seconds.
    bool StrikeObject(SLane& lane, SBullet& bullet, const combat::Chord& chord, const SContact& contact) const;
    bool StrikeLevel(
        SLane& lane, SBullet& bullet, const combat::Chord& chord, const SContact& contact, float& left) const;
    // What is behind a face of the level the bullet has entered by.
    combat::Behind LookBehind(
        SLane& lane, const SBullet& bullet, const Fvector& point, const Fvector& direction, int triangle) const;
    static SImpact& AddImpact(SLane& lane, const SBullet& bullet, const Fvector& from, const Fvector& direction,
        const Fvector& point, const Fvector& normal, u16 object_id, int element, u16 material, combat::Outcome outcome);

    // What the impacts do, on the game's thread.
    static void PlaySoundAt(ref_sound sound, u16 parent_id, const Fvector& point, float loudness);
    void PlayRicochetSound(const SImpact& impact, float loudness);
    void PlayExplodePS(const Fmatrix& xf);
    void ObjectHit(const SImpact& impact, IGameObject& object, const combat::ImpactShow& show);
    //отметка на пораженном объекте
    void FireShotmark(const SImpact& impact, IGameObject* object, const combat::ImpactShow& show, bool ShowMark = true);

public:
    CBulletManager();
    virtual ~CBulletManager();

    void Load();
    void Clear();
    // `direction(i)` is the way the bullet `i` of the volley goes.
    template <class Direction>
    void AddBullets(const SVolley& volley, u32 count, Direction&& direction)
    {
        const SLaunch launch = Prepare(volley);
        Fvector ways{};
        for (u32 i = 0; i < count; ++i)
            ways.add(Launch(launch, direction(i), i < volley.aimed));
        ShiverPlants(launch, ways);
    }

    ScriptBullets& Scripted() { return m_scripted; }

    void CommitEvents(); // @ the start of frame
    void CommitRenderSet(); // @ the end of frame
    void Render();
};
