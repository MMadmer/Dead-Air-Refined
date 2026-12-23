#pragma once
#include "xrCore/PostProcess/PostProcess.hpp"
#include "xrEngine/EffectorPP.h"
#include "xrEngine/NightVision.h"

class CPostprocessAnimator : public CEffectorPP, public BasicPostProcessAnimator
{
    const CNightVision::SLook* m_night_vision{}; // the effect is a device the renderer draws
    float m_interference{}; // what the effect does to a running device

public:
    CPostprocessAnimator(int id, bool cyclic);
    CPostprocessAnimator();
    void Stop(float speed) override;
    void Load(LPCSTR name, bool internalFs = true) override;
    bool Valid() override;
    bool Process(SPPInfo& PPInfo) override;
};

class CPostprocessAnimatorLerp : public CPostprocessAnimator
{
protected:
    Delegate<float()> m_get_factor_func;

public:
    void SetFactorFunc(Delegate<float()> f) { m_get_factor_func = f; }
    bool Process(SPPInfo& PPInfo) override;
};

class CPostprocessAnimatorLerpConst : public CPostprocessAnimator
{
protected:
    float m_power;

public:
    CPostprocessAnimatorLerpConst() { m_power = 1.0f; }
    void SetPower(float val) { m_power = val; }
    bool Process(SPPInfo& PPInfo) override;
};

class CEffectorController;

class CPostprocessAnimatorControlled : public CPostprocessAnimatorLerp
{
    CEffectorController* m_controller;

public:
    ~CPostprocessAnimatorControlled() override;
    CPostprocessAnimatorControlled(CEffectorController* c);
    bool Valid() override;
};
