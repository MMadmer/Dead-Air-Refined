#pragma once
#include "xrCore/PostProcess/PostProcess.hpp"
#include "xrEngine/EffectorPP.h"

class CPostprocessAnimator : public CEffectorPP, public BasicPostProcessAnimator
{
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
    fastdelegate::FastDelegate0<float> m_get_factor_func;

public:
    void SetFactorFunc(fastdelegate::FastDelegate0<float> f) { m_get_factor_func = f; }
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
