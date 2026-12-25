////////////////////////////////////////////////////////////////////////////
//	Module 		: ai_crow.h
//	Description : AI Behaviour for monster "Crow"
////////////////////////////////////////////////////////////////////////////

#include "object/Entity.h"
#include "creature/flight.h"
#include "object/GameObject.h"
#include "xrCore/AnyButLast.h"

class CSE_Abstract;
struct SHit;

#ifndef __XRAY_AI_CROW__
#define __XRAY_AI_CROW__

#include "object/entity_alive.h"
#include "creature/flight.h"
#include "xrCore/AnyButLast.h"
#include "Include/xrRender/KinematicsAnimated.h"

class CMotionDef;
class CBlend;
class IKinematicsAnimated;

class CAI_Crow : public CEntity
{
    using inherited = CEntity;
    enum ECrowStates
    {
        eUndef = -1,
        eDeathFall = 0,
        eDeathDead,
        eFlyIdle,
        eFlyUp,
        eSit
    };

    // constants and types
    enum
    {
        MAX_ANIM_COUNT = 8
    };
    enum
    {
        MAX_SND_COUNT = 8
    };

    // animations
    struct SAnim
    {
        using MotionSVec = svector<MotionID, MAX_ANIM_COUNT>;
        MotionSVec m_Animations;
        const MotionID& GetRandom() { return Random.pick(m_Animations); }
        // Answers whether the model has any of them.
        bool Load(IKinematicsAnimated* visual, cpcstr prefix, cpcstr prefix2);
    };

    struct SSound
    {
        using SoundSVec = svector<ref_sound, MAX_SND_COUNT>;
        SoundSVec m_Sounds;
        AnyButLast m_Takes;
        ref_sound& GetRandom() { return m_Sounds[m_Takes.next(u32(m_Sounds.size()))]; }
        void Load(LPCSTR prefix);
        void Unload();
    };

public:
    void OnHitEndPlaying(CBlend* B);

protected:
    struct SCrowAnimations
    {
        SAnim m_idle;
        SAnim m_fly;
        SAnim m_sit;
        SAnim m_death;
        SAnim m_death_idle;
        SAnim m_death_dead;
    };
    SCrowAnimations m_Anims;
    struct SCrowSounds
    {
        SSound m_idle;
    };
    SCrowSounds m_Sounds;

    ECrowStates st_current, st_target;

    // constants
    float fGoalChangeDeltaMin;
    float fGoalChangeDeltaMax;
    float fMinHeight;
    float fMaxHeight;
    Fvector vVarGoal;
    Fvector vVarGoalMin;
    Fvector vVarGoalMax;
    float fIdleSoundDeltaMin;
    float fIdleSoundDeltaMax;

    // variables
    float fGoalChangeTime;
    float fIdleSoundTime;

    CFlight m_flight;
    // Of the player it looks for a perch, and it flies off when he comes so near.
    float m_perch_range{};
    float m_startled_at{};
    float m_perch_time{}; // it stays there for

    bool bPlayDeathIdle;

    void switch2_FlyUp();
    void switch2_FlyIdle();
    void switch2_Sit();
    void switch2_DeathFall();
    void switch2_DeathDead();

    void state_DeathFall();
    void state_Flying(float dt);
    bool flies() const { return st_current != eDeathFall && st_current != eDeathDead; }
    void choose_goal(float dt);
    ECrowStates motion_of_flight() const;

    void CreateSkeleton();

    void UpdateWorkload(float DT);

public:
    u32 o_workload_frame;
    u32 o_workload_rframe;

public:
    CAI_Crow();
    ~CAI_Crow() override;
    void Load(LPCSTR section) override;
    void init();
    bool net_Spawn(CSE_Abstract* DC) override;
    void net_Destroy() override;
    bool renderable_ShadowGenerate() override { return FALSE; }
    bool renderable_ShadowReceive() override { return FALSE; }
    void renderable_Parts(SceneParts& parts) override;
    void shedule_Update(u32 DT) override;
    void UpdateCL() override;

    CEntity* cast_entity() override { return this; }
    void net_Export(NET_Packet& P) override;

    virtual void g_WeaponBones(int& /**L**/, int& /**R1**/, int& /**R2**/){};

    void HitSignal(float HitAmount, Fvector& local_dir, IGameObject* who, s16 element) override;
    void HitImpulse(float amount, Fvector& vWorldDir, Fvector& vLocalDir) override;
    void Hit(SHit* pHDS) override;
    void Die(IGameObject* who) override;
    virtual float ffGetFov() const { return 150.f; }
    virtual float ffGetRange() const { return 30.f; }
    bool IsVisibleForHUD() override { return false; }
    bool IsVisibleForZones() override { return false; }
    bool UsedAI_Locations() override;
    void create_physic_shell() override;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};

#endif
