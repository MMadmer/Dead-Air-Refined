// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/parts/heavy_step.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "player/Actor.h"
#include "item/CameraEffector.h"
#include "object/Level.h"
#include "object/GameObject.h"
#include "xrEngine/IGame_Level.h"
#include "xrCore/Tuning.h"

namespace
{
struct HeavyStepRules
{
    float felt_within, weaker, weakens;
    Fvector sway, pace;
    void Read(const Tuning::Section& in)
    {
        in(felt_within, "felt_within", 0.01f);
        in(weaker, "weaker", 0.01f);
        in(weakens, "weakens", 0.01f);
        in(sway, "sway");
        in(pace, "pace");
    }
};
const Tuning::Table<HeavyStepRules> g_heavy_step{"engine_heavy_step"};

class StepEffector final : public CEffectorCam
{
    float m_total;
    float m_amplitude;
    float m_periods;
    float m_power;

public:
    StepEffector(float time, float amplitude, float periods, float power)
        : CEffectorCam(eCEPseudoGigantStep, time), m_total(time), m_amplitude(amplitude * power), m_periods(periods),
          m_power(power)
    {
    }

    bool ProcessCam(CameraPose& view) override
    {
        fLifeTime -= Device.fTimeDelta;
        if (fLifeTime < 0)
            return false;

        const float left = fLifeTime / m_total;
        const float turns = m_periods * PI_MUL_2;
        const float k = 1 - left + EPS_L + (1 - m_power);
        const float amplitude = m_amplitude * (PI / 180) / (g_heavy_step->weakens * k * k);
        const Fvector& sway = g_heavy_step->sway;
        const Fvector& pace = g_heavy_step->pace;

        view.turn(amplitude * sway.x * _sin(turns * pace.x * (1.0f - left)),
            amplitude * sway.y * _cos(turns * pace.y * (1.0f - left)),
            amplitude * sway.z * _sin(turns * pace.z * (1.0f - left)));
        return true;
    }
};
} // namespace

void HeavyStep::load(pcstr section)
{
    m_time = pSettings->r_float(section, "step_effector_time");
    m_amplitude = pSettings->r_float(section, "step_effector_amplitude");
    m_periods = pSettings->r_float(section, "step_effector_period_number");
}

void HeavyStep::on_step()
{
    const CActor* const actor = smart_cast<CActor*>(Level().CurrentEntity());
    if (!actor)
        return;

    const float distance = actor->Position().distance_to(body.Position());
    const float within = g_heavy_step->felt_within;
    if (distance < within)
        Actor()->Cameras().AddCamEffector(xr_new<StepEffector>(
            m_time, m_amplitude, m_periods, (within - distance) / (g_heavy_step->weaker * within)));
}
