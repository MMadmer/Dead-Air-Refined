#pragma once
#include "xrEngine/Engine.h"
#include "xrEngine/StatisticsLook.h"
#include "xrCore/xrCore.h"
#include "Include/xrAPI/IPerformanceAlert.hpp"

class PerformanceAlert : public IPerformanceAlert
{
private:
    u32 alertColor;
    float fontBaseSize;
    Fvector2 initialAlertPos, alertPos;

public:
    PerformanceAlert(float fontBaseSize, const Fvector2& alertPos)
    {
        alertColor = g_statistics->alert_colour;
        this->fontBaseSize = fontBaseSize;
        this->initialAlertPos = alertPos;
        this->alertPos = alertPos;
        Reset();
    }

    void Reset() override { alertPos = initialAlertPos; }
    void Print(class IGameFont& font, const char* format, ...) override;
};
