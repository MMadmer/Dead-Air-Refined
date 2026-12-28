#include "StdAfx.h"

#include "interface/UITimeDilator.h"

UITimeDilator* time_dilator;

UITimeDilator* TimeDilator()
{
    if (!time_dilator)
    {
        time_dilator = xr_new<UITimeDilator>();
    }

    return time_dilator;
}

void CloseTimeDilator()
{
    if (time_dilator)
    {
        xr_delete(time_dilator);
    }
}

void UITimeDilator::SetUiTimeFactor(float timeFactor)
{
    uiTimeFactor = timeFactor;
    startTimeDilation();
}

void UITimeDilator::SetModeEnability(UIMode mode, bool status)
{
    enabledModes.set(mode, status);

    if (status)
    {
        startTimeDilation();
    }
    else if (!status && mode == currMode)
    {
        stopTimeDilation();
    }
}

bool UITimeDilator::GetModeEnability(UIMode mode) const
{
    return enabledModes.is(mode);
}

void UITimeDilator::SetCurrentMode(UIMode mode)
{
    currMode = mode;
    if (mode != None)
    {
        startTimeDilation();
    }
    else
    {
        stopTimeDilation();
    }
}

void UITimeDilator::HoldBack(float share, float slowest)
{
    if (share == held_share)
        return;
    // A pace somebody has set meanwhile is the game's from then on.
    if (const float now = Device.time_factor(); !held_share || !fsimilar(now, held_pace))
        pace = now;
    held_share = share;
    held_pace = pace * (1.f + (slowest - 1.f) * share);
    Device.time_factor(held_pace);
}

void UITimeDilator::startTimeDilation()
{
    if (enabledModes.is(currMode) && currMode != None)
        Device.time_factor(uiTimeFactor);
}

void UITimeDilator::stopTimeDilation()
{
    Device.time_factor(1.0f);
}
