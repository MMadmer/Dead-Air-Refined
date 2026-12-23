#pragma once

#include "ParticleEffectDef.h"
#include "Layers/Vulkan/Render/FBasicVisual.h"
#include "Layers/Vulkan/Render/dxParticleCustom.h"

namespace xray::render
{
namespace PS
{
class CParticleEffect : public dxParticleCustom
{
protected:
    particles::Effect m_Effect;
    Fvector m_InitialPosition{};

public:
    CPEDef* m_Def{};
    Fmatrix m_XFORM;

    enum
    {
        flRT_XFORM = (1 << 2), // the particles live in the space of m_XFORM
        flRT_HUDmode = (1 << 3),
    };
    Flags8 m_RT_Flags;

protected:
    void RefreshShader();

public:
    CParticleEffect();
    ~CParticleEffect() override;

    void OnFrame(u32 dt) override;
    void Render(CBackend& cmd_list, float LOD, bool use_fast_geo) override;

private:
    void ParticleRenderStream(FVF::LIT_FLIP* pv, std::span<const particles::Particle> particles);

public:
    void Copy(dxRender_Visual* pFrom) override;

    void OnDeviceCreate() override;
    void OnDeviceDestroy() override;

    void UpdateParent(const Fmatrix& m, const Fvector& velocity, BOOL bXFORM) override;

    virtual BOOL Compile(CPEDef* def);

    CPEDef* GetDefinition() const { return m_Def; }
    std::span<const particles::Particle> Particles() const { return m_Effect.particles(); }
    // Who is told of the particles that come and go.
    void SetListener(particles::Listener* listener) { m_Effect.set_listener(listener); }

    void Play() override;
    void Stop(BOOL bDefferedStop = TRUE) override;
    BOOL IsPlaying() override { return m_Effect.playing(); }
    void SetHudMode(BOOL b) override { m_RT_Flags.set(flRT_HUDmode, b); }
    BOOL GetHudMode() override { return m_RT_Flags.is(flRT_HUDmode); }
    float GetTimeLimit() override
    {
        VERIFY(m_Def);
        return m_Def->m_Behaviour.limited ? m_Def->m_Behaviour.time_limit : -1.f;
    }

    const shared_str Name() override
    {
        VERIFY(m_Def);
        return m_Def->m_Name;
    }

    u32 ParticlesCount() override;
};
}
//---------------------------------------------------------------------------
} // namespace xray::render
