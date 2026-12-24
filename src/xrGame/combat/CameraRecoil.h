// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How the shots of a weapon throw its user's aim about, in radians.
#pragma once

#include "xrCore/xrCore.h"

struct CameraRecoil
{
    float RelaxSpeed{EPS_L};
    float RelaxSpeed_AI{EPS_L};
    float Dispersion{EPS};
    float DispersionInc{};
    float DispersionFrac{1.f};
    float MaxAngleVert{EPS};
    float MaxAngleHorz{EPS};
    float StepAngleHorz{};
    bool ReturnMode{};
    bool StopReturn{};
};
