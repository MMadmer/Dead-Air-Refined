// Level_Bullet_Manager.h:  для обеспечения полета пули по траектории
//							все пули и осколки передаются сюда
//////////////////////////////////////////////////////////////////////

#pragma once

#include "WeaponAmmo.h"
#include "Tracer.h"
#include "xrCDB/xrCDB.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrCommon/xr_vector.h"
#include "xrSound/Sound.h"
#include "combat/Ballistics.h"

// What a shot is from the muzzle to the end: what the thing it strikes is told of it.
struct SShot
{
    u32 id{};
    u16 parent_id{}; // who fired
    u16 weapon_id{};
    u16 material_idx{};
    u8 color_id{};
    bool tracer{};
    bool explosive{};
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
    u64 struck_parts{};
    u16 struck_object{ u16(-1) };

    bool bounced{};
    bool whined{};
    // The last people it has flown past.
    u16 missed[4]{ u16(-1), u16(-1), u16(-1), u16(-1) };
    u8 missed_next{};
};

class CLevel;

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
        u16 parent_id;
        ALife::EHitType hit_type;
    };

    struct STracerPiece
    {
        Fvector head;
        Fvector tail;
        float speed;
        u16 parent_id;
        u8 color_id;
    };

protected:
    xr_vector<ref_sound> m_WhineSounds;
    xr_vector<ref_sound> m_RicochetSounds;
    xr_vector<shared_str> m_ExplodeParticles;

    //список пуль находящихся в данный момент на уровне
    xr_vector<SBullet> m_Bullets;
    xr_vector<SImpact> m_Impacts;
    xr_vector<SWhine> m_Whines;

    // The job writes the pieces of the next frame while this frame's are drawn.
    xr_vector<STracerPiece> m_tracer_pieces;
    xr_vector<STracerPiece> m_next_tracer_pieces;
    bool m_tracers_ready{};

    // Of the job alone.
    CDB::COLLIDER m_collider;
    collide::rq_results m_rq_results;
    xr_vector<combat::Face> m_faces;

    u32 m_next_id{};
    u32 m_seed{};

#ifdef DEBUG
    std::thread::id m_thread_id;

    using BulletPoints = xr_vector<Fvector>;
    BulletPoints m_bullet_points;
    BulletPoints m_next_bullet_points;
#endif // #ifdef DEBUG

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
    // The flight of the bullets, run by the job.
    void UpdateWorkload();
    // Returns whether the bullet goes on.
    bool Fly(SBullet& bullet, float dt);
    static void Restart(SBullet& bullet, const Fvector& position, const Fvector& direction, float speed);

    bool FirstContact(SBullet& bullet, const combat::Chord& chord, SContact& contact);
    bool NearestObject(const SBullet& bullet, const Fvector& start, const Fvector& direction, float range,
        SPassedList* passed, SContact& contact);
    static bool MayStrike(const collide::ray_defs& rd, IGameObject* object, LPVOID params);
    static bool TakeObject(collide::rq_result& result, LPVOID params);
    void FlownPast(SBullet& bullet, const Fvector& start, const Fvector& direction, const SPassedList& passed,
        const SContact* struck);

    // What becomes of the bullet; `left` is what is left of the frame, in seconds.
    bool StrikeObject(SBullet& bullet, const combat::Chord& chord, const SContact& contact);
    bool StrikeLevel(SBullet& bullet, const combat::Chord& chord, const SContact& contact, float& left);
    // The way through the solid behind a face of the level: the face the bullet leaves by, or nothing when the face is a
    // sheet. `stops` when something inside does not let the bullet through.
    const combat::Face* SolidBehind(
        const SBullet& bullet, const Fvector& point, const Fvector& direction, int triangle, bool& stops);
    SImpact& AddImpact(const SBullet& bullet, const Fvector& from, const Fvector& direction, const Fvector& point,
        const Fvector& normal, u16 object_id, int element, u16 material, combat::Outcome outcome);

    // What the impacts do, on the game's thread.
    void PlayRicochetSound(const SImpact& impact);
    void PlayExplodePS(const Fmatrix& xf);
    void ObjectHit(const SImpact& impact, IGameObject& object);
    //отметка на пораженном объекте
    void FireShotmark(const SImpact& impact, IGameObject* object, bool ShowMark = true);

public:
    CBulletManager();
    virtual ~CBulletManager();

    void Load();
    void Clear();
    // `late`: by how many seconds the shot left before the end of the frame it is fired in (combat::FireClock::age).
    void AddBullet(const Fvector& position, const Fvector& direction, float starting_speed, float power, float impulse,
        u16 sender_id, u16 sendersweapon_id, ALife::EHitType e_hit_type, float maximum_distance,
        const CCartridge& cartridge, float const air_resistance_factor, bool AimBullet = false, int iShotNum = 0,
        float late = 0.f);

    void CommitEvents(); // @ the start of frame
    void CommitRenderSet(); // @ the end of frame
    void Render();
};
