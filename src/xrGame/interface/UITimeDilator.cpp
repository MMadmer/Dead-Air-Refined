#include "StdAfx.h"

#include "interface/UITimeDilator.h"

UITimeDilator* TimeDilator()
{
    static UITimeDilator dilator;
    return &dilator;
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

void UITimeDilator::Keep(const float speed)
{
    const float now = Device.time_factor();
    const bool own = fsimilar(now, usual) || fsimilar(now, 1.f);
    if (!held_share && own && !fsimilar(now, speed))
        Device.time_factor(speed);
    usual = speed;
}

void UITimeDilator::Rest()
{
    HoldBack(0.f, 1.f);
    currMode = None;
    Keep(1.f);
}

void UITimeDilator::startTimeDilation()
{
    if (enabledModes.is(currMode) && currMode != None)
        Device.time_factor(uiTimeFactor);
}

void UITimeDilator::stopTimeDilation()
{
    Device.time_factor(usual);
}
