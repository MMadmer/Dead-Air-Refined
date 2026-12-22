// DummyObject.h: interface for the CHangingLamp class.
//
//////////////////////////////////////////////////////////////////////

#ifndef HangingLampH
#define HangingLampH
#pragma once

#include "GameObject.h"
#include "PhysicsShellHolder.h"
#include "PHSkeleton.h"

// refs
class CLAItem;
class CPhysicsElement;
class CSE_ALifeObjectHangingLamp;
class CPHElement;
class CHangingLamp : public CPhysicsShellHolder, public CPHSkeleton
{ // need m_pPhysicShell
    using inherited = CPhysicsShellHolder;

private:
    u16 light_bone;
    u16 ambient_bone;

    ref_light light_render;
    ref_light light_ambient;
    CLAItem* lanim;
    float ambient_power;
    BOOL m_bState;
    bool m_useExtraLight{};
    bool m_extraLightShadow{};
    bool m_configVolumetricEnabled{};
    bool m_volumetricRequested{};
    bool m_qualityGatedAmbient{};
    u32 m_appliedLightingQuality{u32(-1)};
    float m_configVolumetricQuality{.5f};
    float m_configVolumetricIntensity{.5f};

    ref_glow glow_render;
    ref_sound m_idle_sound;
    ref_sound m_break_sound;

    float fHealth;
    float fBrightness;
    void CreateBody(CSE_ALifeObjectHangingLamp* lamp);
    void Init();
    void RespawnInit();
    bool Alive() { return fHealth > 0.f; }
public:
    CHangingLamp();
    ~CHangingLamp() override;
    void TurnOn();
    void TurnOff();
    bool IsOn() const { return light_render && light_render->get_active(); }
    void Load(LPCSTR section) override;
    bool net_Spawn(CSE_Abstract* DC) override;
    void net_Destroy() override;
    void shedule_Update(u32 dt) override; // Called by sheduler
    void UpdateCL() override; // Called each frame, so no need for dt

    void SpawnInitPhysics(CSE_Abstract* D) override;
    CPhysicsShellHolder* PPhysicsShellHolder() override { return PhysicsShellHolder(); };
    void CopySpawnInit() override;
    void net_Save(NET_Packet& P) override;
    bool net_SaveRelevant() override;
    void save(NET_Packet& output_packet) override;
    void load(IReader& input_packet) override;

    bool renderable_ShadowGenerate() override { return TRUE; }
    bool renderable_ShadowReceive() override { return TRUE; }
    void Hit(SHit* pHDS) override;
    void net_Export(NET_Packet& P) override;
    void net_Import(NET_Packet& P) override;
    bool UsedAI_Locations() override;

    void Center(Fvector& C) const override;
    float Radius() const override;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};

#endif // HangingLampH
