#pragma once

#include "Layers/Vulkan/Render/dxParticleCustom.h"

#include "xrParticles/particle_effect.h"

namespace xray::render
{
namespace PS
{
class CPEDef;
class CParticleEffect;

class CPGDef
{
public:
    shared_str m_Name;
    Flags32 m_Flags;
    float m_fTimeLimit;
    struct SEffect
    {
        enum
        {
            flDefferedStop = (1 << 0),
            flOnPlayChild = (1 << 1),
            flEnabled = (1 << 2),
            flOnPlayChildRewind = (1 << 4),
            flOnBirthChild = (1 << 5),
            flOnDeadChild = (1 << 6),
        };
        Flags32 m_Flags;
        shared_str m_EffectName;
        shared_str m_OnPlayChildName;
        shared_str m_OnBirthChildName;
        shared_str m_OnDeadChildName;
        // The definitions of those names, null for an effect that is not played (CPSLibrary::ResolveGroups).
        CPEDef* m_Effect{};
        CPEDef* m_OnPlayChild{};
        CPEDef* m_OnBirthChild{};
        CPEDef* m_OnDeadChild{};
        float m_Time0;
        float m_Time1;
        SEffect()
        {
            m_Flags.zero(); /*set(flEnabled)*/
            m_Time0 = 0;
            m_Time1 = 0;
        }
    };

    using EffectVec = xr_vector<SEffect*>;
    EffectVec m_Effects;
public:
    CPGDef();
    ~CPGDef();
    void SetName(LPCSTR name);

    BOOL Load(IReader& F);
    BOOL Load2(CInifile& ini);
};

class CParticleGroup : public dxParticleCustom
{
    const CPGDef* m_Def{};
    float m_CurrentTime{};
    Fvector m_InitialPosition{};

public:
    using VisualVec = xr_vector<dxRender_Visual*>;
    // An effect of the group with the effects its particles play: a related one lives with its particle and follows
    // it (their order is the particles'), a free one is on its own.
    struct SItem final : particles::Listener
    {
        const CPGDef::SEffect* _def{};
        dxRender_Visual* _effect{};
        VisualVec _children_related;
        VisualVec _children_free;

        void Set(const CPGDef::SEffect& def, CParticleEffect* e);
        void Clear();

        u32 GetVisuals(xr_vector<dxRender_Visual*>& visuals)
        {
            visuals.reserve(_children_related.size() + _children_free.size() + 1);
            if (_effect)
                visuals.push_back(_effect);
            visuals.insert(visuals.end(), _children_related.begin(), _children_related.end());
            visuals.insert(visuals.end(), _children_free.begin(), _children_free.end());
            return u32(visuals.size());
        }

        void OnDeviceCreate();
        void OnDeviceDestroy();

        void on_birth(const particles::Particle& particle) override;
        void on_death(const particles::Particle& particle, u32 index) override;
        void StartChild(CPEDef* child, const particles::Particle& particle, VisualVec& children);

        void UpdateParent(const Fmatrix& m, const Fvector& velocity, BOOL bXFORM);
        void OnFrame(u32 u_dt, Fbox& box, bool& bPlaying);

        u32 ParticlesCount();
        bool IsPlaying() const;
        void Play();
        void Stop(BOOL def_stop);
    };
    using SItemVec = xr_vector<SItem>;
    SItemVec items;

public:
    enum
    {
        flRT_Playing = (1 << 0),
        flRT_DefferedStop = (1 << 1),
    };
    Flags8 m_RT_Flags;

public:
    CParticleGroup();
    ~CParticleGroup() override;
    void OnFrame(u32 dt) override;

    void Copy(dxRender_Visual* /*pFrom*/) override { FATAL("Can't duplicate particle system - NOT IMPLEMENTED"); }
    void OnDeviceCreate() override;
    void OnDeviceDestroy() override;

    void UpdateParent(const Fmatrix& m, const Fvector& velocity, BOOL bXFORM) override;

    BOOL Compile(CPGDef* def);

    const CPGDef* GetDefinition() { return m_Def; }
    void Play() override;
    void Stop(BOOL bDefferedStop = TRUE) override;
    BOOL IsPlaying() override { return m_RT_Flags.is(flRT_Playing); }
    void SetHudMode(BOOL b) override;
    BOOL GetHudMode() override;

    float GetTimeLimit() override
    {
        VERIFY(m_Def);
        return m_Def->m_fTimeLimit;
    }

    const shared_str Name() override
    {
        VERIFY(m_Def);
        return m_Def->m_Name;
    }

    u32 ParticlesCount() override;
};
}
//----------------------------------------------------
#define PGD_VERSION 0x0003
#define PGD_CHUNK_VERSION 0x0001
#define PGD_CHUNK_NAME 0x0002
#define PGD_CHUNK_FLAGS 0x0003
#define PGD_CHUNK_EFFECTS 0x0004 // obsolete
#define PGD_CHUNK_TIME_LIMIT 0x0005
#define PGD_CHUNK_EFFECTS2 0x0007
} // namespace xray::render
