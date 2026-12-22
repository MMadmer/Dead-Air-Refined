////////////////////////////////////////////////////////////////////////////
//	Module 		: ai_crow.h
//	Description : AI Behaviour for monster "Crow"
////////////////////////////////////////////////////////////////////////////

#ifndef __XRAY_AI_CROW__
#define __XRAY_AI_CROW__

#include "entity_alive.h"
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
        eFlyUp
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
        const MotionID& GetRandom() { return m_Animations[Random.randI(0, m_Animations.size())]; }
        void Load(IKinematicsAnimated* visual, cpcstr prefix, cpcstr prefix2);
    };

    struct SSound
    {
        using SoundSVec = svector<ref_sound, MAX_SND_COUNT>;
        SoundSVec m_Sounds;
        ref_sound& GetRandom() { return m_Sounds[Random.randI(0, m_Sounds.size())]; }
        void Load(LPCSTR prefix);
        void SetPosition(const Fvector& pos);
        void Unload();
    };

public:
    void OnHitEndPlaying(CBlend* B);

protected:
    struct SCrowAnimations
    {
        SAnim m_idle;
        SAnim m_fly;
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

    Fvector vOldPosition;
    ECrowStates st_current, st_target;
    // parameters block
    Fvector vGoalDir;
    Fvector vCurrentDir;
    Fvector vHPB;
    float fDHeading;

    // constants
    float fGoalChangeDeltaMin;
    float fGoalChangeDeltaMax;
    float fSpeedMin;
    float fSpeedMax;
    float fASpeedMin;
    float fASpeedMax;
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

    //
    bool bPlayDeathIdle;

    void switch2_FlyUp();
    void switch2_FlyIdle();
    void switch2_DeathFall();
    void switch2_DeathDead();

    void state_DeathFall();
    void state_Flying(float dt);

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
    void renderable_Render(u32 context_id, IRenderable* root) override;
    void shedule_Update(u32 DT) override;
    void UpdateCL() override;

    CEntity* cast_entity() override { return this; }
    void net_Export(NET_Packet& P) override;
    void net_Import(NET_Packet& P) override;

    void g_fireParams(const CHudItem* /**pHudItem**/, Fvector& /**P**/, Fvector& /**D**/) override{};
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
