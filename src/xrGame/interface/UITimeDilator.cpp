#include "StdAfx.h"

#include "interface/UITimeDilator.h"

#include "xrEngine/Accessibility.h"

UITimeDilator* TimeDilator()
{
    static UITimeDilator dilator;
    return &dilator;
}

void UITimeDilator::SetUiTimeFactor(float timeFactor)
{
    uiTimeFactor = timeFactor;
    m_asked_since = false;
    apply();
}

void UITimeDilator::SetModeEnability(UIMode mode, bool status)
{
    enabledModes.set(mode, status);
    if (status)
        m_asked_since = false;
    apply();
}

bool UITimeDilator::GetModeEnability(UIMode mode) const
{
    return enabledModes.is(mode);
}

void UITimeDilator::SetCurrentMode(UIMode mode)
{
    currMode = mode;
    m_asked_since = false;
    apply();
}

void UITimeDilator::LetScene(bool has_pda)
{
    m_scene_has_pda = has_pda;
    apply();
}

void UITimeDilator::HoldBack(Holder who, float share)
{
    m_shares[who] = share;
    apply();
}

void UITimeDilator::Ask(float pace)
{
    m_asked = fsimilar(pace, 1.f) || fsimilar(pace, g_accessibility.game_speed) ? 0.f : pace;
    m_asked_since = true;
    apply();
}

void UITimeDilator::Keep()
{
    m_in_world = true;
    if (fsimilar(m_asked, g_accessibility.game_speed))
        m_asked = 0.f;
    apply();
}

void UITimeDilator::Rest()
{
    m_shares.fill(1.f);
    currMode = None;
    m_scene_has_pda = m_in_world = false;
    apply();
}

float UITimeDilator::usual() const
{
    if (m_asked)
        return m_asked;
    return m_in_world ? g_accessibility.game_speed : 1.f;
}

bool UITimeDilator::slowed() const
{
    return currMode != None && enabledModes.is(currMode) && !(currMode == Pda && m_scene_has_pda) && !m_asked_since &&
        !fsimilar(uiTimeFactor, 1.f);
}

float UITimeDilator::Pace() const
{
    float pace = slowed() ? uiTimeFactor : usual();
    for (const float share : m_shares)
        pace *= share;
    return pace;
}

void UITimeDilator::apply() const
{
    if (const float pace = Pace(); pace != Device.time_factor())
        Device.time_factor(pace);
}
