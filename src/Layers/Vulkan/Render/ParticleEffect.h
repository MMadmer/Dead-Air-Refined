#pragma once

#include "ParticleEffectDef.h"
#ifdef _EDITOR
#include "Layers/Vulkan/Render/FBasicVisual.h"
#include "Layers/Vulkan/Render/dxParticleCustom.h"
#else // _EDITOR
#include "Layers/Vulkan/Render/FBasicVisual.h"
#include "Layers/Vulkan/Render/dxParticleCustom.h"
#endif // _EDITOR

namespace xray::render::RENDER_NAMESPACE
{
namespace PS
{
class ECORE_API CParticleEffect : public dxParticleCustom
{
    //		friend void ParticleRenderStream( LPVOID lpvParams );
    friend class CPEDef;

protected:
    float m_fElapsedLimit;

    int m_HandleEffect;
    int m_HandleActionList;

    s32 m_MemDT;

    Fvector m_InitialPosition;

public:
    CPEDef* m_Def;
    Fmatrix m_XFORM;

protected:
    DestroyCallback m_DestroyCallback;
    CollisionCallback m_CollisionCallback;

public:
    enum
    {
        flRT_Playing = (1 << 0),
        flRT_DefferedStop = (1 << 1),
        flRT_XFORM = (1 << 2),
        flRT_HUDmode = (1 << 3),
    };
    Flags8 m_RT_Flags;

protected:
    BOOL SaveActionList(IWriter& F);
    BOOL LoadActionList(IReader& F);

    void RefreshShader();

public:
    CParticleEffect();
    ~CParticleEffect() override;

    void OnFrame(u32 dt) override;

    u32 RenderTO();
    void Render(CBackend& cmd_list, float LOD, bool use_fast_geo) override;

private:
    void ParticleRenderStream(FVF::LIT_FLIP* pv, u32 count, PAPI::Particle* particles);

public:
    void Copy(dxRender_Visual* pFrom) override;

    void OnDeviceCreate() override;
    void OnDeviceDestroy() override;

    void UpdateParent(const Fmatrix& m, const Fvector& velocity, BOOL bXFORM) override;

    virtual BOOL Compile(CPEDef* def);

    CPEDef* GetDefinition() const { return m_Def; }
    int GetHandleEffect() const { return m_HandleEffect; }
    int GetHandleActionList() { return m_HandleActionList; }
    void Play() override;
    void Stop(BOOL bDefferedStop = TRUE) override;
    BOOL IsPlaying() override { return m_RT_Flags.is(flRT_Playing); }
    void SetHudMode(BOOL b) override { m_RT_Flags.set(flRT_HUDmode, b); }
    BOOL GetHudMode() override { return m_RT_Flags.is(flRT_HUDmode); }
    float GetTimeLimit() override
    {
        VERIFY(m_Def);
        return m_Def->m_Flags.is(CPEDef::dfTimeLimit) ? m_Def->m_fTimeLimit : -1.f;
    }

    const shared_str Name() override
    {
        VERIFY(m_Def);
        return m_Def->m_Name;
    }

    void SetDestroyCB(DestroyCallback destroy_cb) { m_DestroyCallback = destroy_cb; }
    void SetCollisionCB(CollisionCallback collision_cb) { m_CollisionCallback = collision_cb; }
    void SetBirthDeadCB(PAPI::OnBirthParticleCB bc, PAPI::OnDeadParticleCB dc, void* owner, u32 p) const;

    u32 ParticlesCount() override;
};
void OnEffectParticleBirth(void* owner, u32 param, PAPI::Particle& m, u32 idx);
void OnEffectParticleDead(void* owner, u32 param, PAPI::Particle& m, u32 idx);

extern const u32 uDT_STEP;
extern const float fDT_STEP;
}
//---------------------------------------------------------------------------
} // namespace xray::render::RENDER_NAMESPACE
