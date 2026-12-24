/////////////////////////////////////////////////////
// Аномальная зона: "мясорубка"
// При попадании живого объекта в зону происходит
// электрический разряд
// Зона восстанавливает заряд через определенное время
// (через m_dwPeriod заряжается с 0 до m_fMaxPower)
//
/////////////////////////////////////////////////////
#pragma once

#include "GraviZone.h"
#include "TeleWhirlwind.h"
#include "PhysicsShellHolder.h"
#include "PHDestroyable.h"

class CMincer : public CBaseGraviZone, public CPHDestroyableNotificator
{
private:
    using inherited = CBaseGraviZone;
    CTeleWhirlwind m_telekinetics;
    shared_str m_torn_particles;
    ref_sound m_tearing_sound;
    float m_fActorBlowoutRadiusPercent;

public:
    CTelekinesis& Telekinesis() override { return m_telekinetics; }
    env::WindSource::Shape AirShape() const override { return env::WindSource::Shape::vortex; }
public:
    CMincer();
    ~CMincer() override;
    void OnStateSwitch(EZoneState new_state) override;
    bool feel_touch_contact(IGameObject* O) override;
    void feel_touch_new(IGameObject* O) override;
    void Load(LPCSTR section) override;
    bool BlowoutState() override;
    void AffectPullDead(CPhysicsShellHolder* GO, const Fvector& throw_in_dir, float dist) override {}
    void AffectPullAlife(CEntityAlive* EA, const Fvector& throw_in_dir, float dist) override;
    void AffectThrow(SZoneObjectInfo* O, CPhysicsShellHolder* GO, const Fvector& throw_in_dir, float dist) override;
    void ThrowInCenter(Fvector& C) override;
    bool net_Spawn(CSE_Abstract* DC) override;
    void net_Destroy() override;
    void Center(Fvector& C) const override;
    void NotificateDestroy(CPHDestroyableNotificate* dn) override;
    float BlowoutRadiusPercent(CPhysicsShellHolder* GO) override;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};
