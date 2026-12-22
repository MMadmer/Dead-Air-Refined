#pragma once
#include "CameraEffector.h"

class CPseudogigantStepEffector : public CEffectorCam
{
    using inherited = CEffectorCam;

    float total;
    float max_amp;
    float period_number;
    float power;

public:
    CPseudogigantStepEffector(float time, float amp, float periods, float power);
    bool ProcessCam(SCamEffectorInfo& info) override;
};
