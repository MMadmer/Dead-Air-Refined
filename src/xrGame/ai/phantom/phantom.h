#pragma once
#include "Entity.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "xrEngine/ObjectRef.h"
#include "xrEngine/Feel_Touch.h"

class CSE_Abstract;
struct SHit;

class CParticlesObject;

class CPhantom : public CEntity
{
    using inherited = CEntity;

private:
    enum EState
    {
        stInvalid = -2,
        stIdle = -1,
        stBirth = 0,
        stFly = 1,
        stContact = 2,
        stShoot = 3,
        stCount
    };
    EState m_CurState;
    EState m_TgtState;

    void SwitchToState_internal(EState new_state);
    void SwitchToState(EState new_state) { m_TgtState = new_state; }
    void OnIdleState();
    void OnFlyState();
    void OnDeadState();

    void UpdateFlyMedia();

    Delegate<void()> UpdateEvent;

private:
    struct SStateData
    {
        shared_str particles;
        ref_sound sound;
        MotionID motion;
    };
    SStateData m_state_data[stCount];

private:
    CParticlesObject* m_fly_particles;
    static void animation_end_callback(CBlend* B);

private:
    ObjectRef<IGameObject> m_enemy;

    float fSpeed;
    float fASpeed;
    Fvector2 vHP;

    float fContactHit;

    Fmatrix XFORM_center();

    CParticlesObject* PlayParticles(const shared_str& name, BOOL bAutoRemove, const Fmatrix& xform);

    void UpdatePosition(const Fvector& tgt_pos);

    void PsyHit(const IGameObject* object, float value);

public:
    CPhantom();
    ~CPhantom() override;

    void Load(LPCSTR section) override;
    bool net_Spawn(CSE_Abstract* DC) override;
    void net_Destroy() override;

    void net_Export(NET_Packet& P) override;
    void save(NET_Packet& output_packet) override;
    void load(IReader& input_packet) override;

    void shedule_Update(u32 DT) override;
    void UpdateCL() override;

    void HitSignal(float HitAmount, Fvector& local_dir, IGameObject* who, s16 element) override {}
    void HitImpulse(float amount, Fvector& vWorldDir, Fvector& vLocalDir) override {}
    void Hit(SHit* pHDS) override;

    bool IsVisibleForHUD() override { return false; }
    bool IsVisibleForZones() override { return false; }
    bool UsedAI_Locations() override { return false; }
    CEntity* cast_entity() override { return this; }

    void SetEnemy(IGameObject* enemy) { m_enemy = enemy; } //Alundaio
};
