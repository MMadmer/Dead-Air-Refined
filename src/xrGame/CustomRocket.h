//////////////////////////////////////////////////////////////////////
// CustomRocket.h:	ракета, которой стреляет RocketLauncher
//					(умеет лететь, светиться и отыгрывать партиклы)
//////////////////////////////////////////////////////////////////////

#pragma once

#include "light_fixture.h"
#include "physic_item.h"
#include "xrEngine/ObjectRef.h"
#include "xrSound/SoundEvent.h"
#include "xrPhysics/PHUpdateObject.h"
#include "xrEngine/Feel_Touch.h"

class CGameObject;
class CParticlesObject;
class CSE_Abstract;

class CRocketLauncher;
struct SRoketContact
{
    bool contact;
    Fvector pos;
    Fvector up;
    SRoketContact() { contact = false; }
};

class CCustomRocket : public CPhysicItem, public CPHUpdateObject
{
private:
    using inherited = CPhysicItem;
    friend CRocketLauncher;

public:
    //////////////////////////////////////////////////////////////////////////
    //	Generic
    //////////////////////////////////////////////////////////////////////////

    CCustomRocket();
    ~CCustomRocket() override;

    void Load(LPCSTR section) override;
    bool net_Spawn(CSE_Abstract* DC) override;
    void net_Destroy() override;
    bool AlwaysTheCrow() override { return true; }
    void reinit() override;
    void reload(LPCSTR section) override;

    void OnH_A_Independent() override;
    void OnH_B_Independent(bool just_before_destroy) override;
    void OnH_B_Chield() override;
    void OnH_A_Chield() override;
    void UpdateCL() override;

    bool UsedAI_Locations() override { return (false); }
    virtual bool Useful() const { return (m_eState == eInactive); }
    //создание физической оболочки
    void activate_physic_shell() override;
    void create_physic_shell() override;

    void PhDataUpdate(float step) override;
    void PhTune(float step) override;

    //////////////////////////////////////////////////////////////////////////
    //	Rocket Properties
    //////////////////////////////////////////////////////////////////////////
public:
    virtual void StartEngine();
    virtual void StopEngine();
    virtual void UpdateEngine();
    virtual void UpdateEnginePh();

    virtual void StartFlying();
    virtual void StopFlying();

    virtual void SetLaunchParams(const Fmatrix& xform, const Fvector& vel, const Fvector& angular_vel);

    bool m_bLaunched;

protected:
    //указатель на владельца RocketLauncher - который стреляет ракету
    ObjectRef<CGameObject> m_pOwner;

    SRoketContact m_contact;
    //параметры которые задаются RocketLauncher-ом перед пуском
    Fmatrix m_LaunchXForm;
    Fvector m_vLaunchVelocity;
    Fvector m_vLaunchAngularVelocity;

    enum ERocketState
    {
        eInactive, //ракета неактивна и находиться в инвентаре
        eEngine, //включен двигатель
        eFlying, //просто летим
        eCollide //произошло столкновение с препятствием
    };

    //текущее состояние ракеты
    ERocketState m_eState;

    //двигатель присутствует
    bool m_bEnginePresent;
    //время работы двигателя с момента старта
    int m_dwEngineWorkTime;
    //сила работы двигателя (размер импульса в секунду)
    float m_fEngineImpulse;
    float m_fEngineImpulseUp;
    //текущее время работы двигателя
    int m_dwEngineTime;

    //обработка столкновения
    virtual void Contact(const Fvector& pos, const Fvector& normal);
    void PlayContact();
    static void on_contact(const SPHContactEvent& contact);

    //////////////////////////////////////////////////////////////////////////
    //	Lights
    //////////////////////////////////////////////////////////////////////////
protected:
    //флаг, что подсветка может быть включена
    bool m_bLightsEnabled;
    //флаг, что подсветка будет остановлена
    //вместе с двигателем
    bool m_bStopLightsWithEngine;
    //подсветка во время полета и работы двигателя
    LightFixture m_trail_light;
    Fcolor m_TrailLightColor;
    float m_fTrailLightRange;
    SoundEvent m_flyingSound;
    u32 m_flying_speed{ SoundEvent::NONE }, m_flying_load{ SoundEvent::NONE };

protected:
    virtual void StartLights();
    virtual void StopLights();

    //////////////////////////////////////////////////////////////////////////
    //	Particles
    //////////////////////////////////////////////////////////////////////////
protected:
    //имя партиклов двигателя
    shared_str m_sEngineParticles;
    CParticlesObject* m_pEngineParticles;
    //имя партиклов полета
    shared_str m_sFlyParticles;
    CParticlesObject* m_pFlyParticles;

    Fvector m_vPrevVel;
    float m_time_to_explode;
#ifdef DEBUG
    float gbg_rocket_speed1;
    float gbg_rocket_speed2;
#endif
protected:
    virtual void StartEngineParticles();
    virtual void StopEngineParticles();
    virtual void StartFlyParticles();
    virtual void StopFlyParticles();
    // How fast it goes and whether its engine burns.
    void TellFlyingSound();

    virtual void UpdateParticles();
#ifdef DEBUG
    void deactivate_physics_shell() override;
#endif
};
