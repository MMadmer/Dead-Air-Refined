// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Hud/UISaveIndicator.h"

#include "xrInterface/Model/Hud.h"
#include "xrInterface/Views/Hud/UIHudLook.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
// a request reaches the save queues through the local server: its first moments count as in flight
constexpr u32 save_grace_ms = 500;
// the frames the save's thumbnail is taken from must not carry the sign
constexpr u32 save_thumbnail_frames = 2;
constexpr float save_opacity = 0.85f;

float save_smooth(float x)
{
    x = std::clamp(x, 0.f, 1.f);
    return x * x * (3.f - 2.f * x);
}

// past 1 and back: the tick pops instead of growing
float save_pop(float x)
{
    x = std::clamp(x, 0.f, 1.f) - 1.f;
    constexpr float overshoot = 1.2f;
    return 1.f + (overshoot + 1.f) * x * x * x + overshoot * x * x;
}

u32 save_mix(u32 a, u32 b, float t)
{
    t = std::clamp(t, 0.f, 1.f);
    const auto channel = [&](u32 x, u32 y) { return u32(iFloor(float(x) + (float(y) - float(x)) * t + 0.5f)); };
    return color_rgba(channel(color_get_R(a), color_get_R(b)), channel(color_get_G(a), color_get_G(b)),
        channel(color_get_B(a), color_get_B(b)), channel(color_get_A(a), color_get_A(b)));
}
} // namespace

void CUISaveIndicator::ReadLook()
{
    m_lookRead = true;
    if (const SUIShapeSkin* const skin = UITheme::Skin("hud_save"))
        m_look.ring = skin->looks[SUIShapeSkin::Normal];

    CUIXml xml;
    if (!xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "ui_save_indicator.xml", false))
        return;
    const auto read = [&](pcstr name, float& value) { value = xml.ReadAttribFlt("save_indicator", 0, name, value); };
    read("right", m_look.right);
    read("y", m_look.y);
    read("size", m_look.size);
    read("slide", m_look.slide);
    read("mask", m_look.maskShare);
    read("badge", m_look.badgeShare);
    read("arc", m_look.arc);
    read("enter", m_look.enter);
    read("spin", m_look.spin);
    read("close", m_look.close);
    read("badge_in", m_look.badgeIn);
    read("shake", m_look.shake);
    read("hold", m_look.hold);
    read("hold_failed", m_look.holdFailed);
    read("exit", m_look.exit);
}

void CUISaveIndicator::Enter(Phase phase, u32 now)
{
    m_phase = phase;
    m_phaseAt = now;
    m_from = m_shown;
}

void CUISaveIndicator::Request(u32 holdMs)
{
    const u32 now = Device.dwTimeContinual;
    m_holdMs = holdMs;
    m_requestFrame = Device.dwFrame;
    if (m_phase != Phase::Saving)
    {
        m_failed = false;
        Enter(Phase::Saving, now);
    }
    m_finished = false;
    m_requestedAt = now;
}

void CUISaveIndicator::Finish(bool succeeded)
{
    m_failed |= !succeeded;
    m_finished = true;
    // a save nobody announced (a script's own, say) still reports how it went
    if (m_phase == Phase::Idle)
        Enter(Phase::Result, Device.dwTimeContinual);
}

void CUISaveIndicator::Render()
{
    if (m_phase == Phase::Idle || m_drawnFrame == Device.dwFrame)
        return;
    m_drawnFrame = Device.dwFrame;
    if (!m_lookRead)
        ReadLook();
    const Look& look = m_look;

    const u32 now = Device.dwTimeContinual;
    if (m_phase == Phase::Saving)
    {
        const bool inFlight = ui::hud().saving() || now - m_requestedAt < m_holdMs ||
            (!m_finished && now - m_requestedAt < save_grace_ms);
        if (!inFlight)
        {
            m_angle = std::fmod(Seconds(now) / std::max(look.spin, 0.1f), 1.f) * PI_MUL_2;
            Enter(Phase::Result, now);
        }
    }

    const float t = Seconds(now);
    const float enter = std::max(look.enter, 0.01f);
    float shown, angle, arc, badge = 0.f, failure = 0.f, dx = 0.f;
    if (m_phase == Phase::Saving)
    {
        // in from where it was, the arc running round
        shown = m_from + (1.f - m_from) * save_smooth(t / enter);
        angle = t / std::max(look.spin, 0.1f) * PI_MUL_2;
        arc = look.arc;
        m_shown = shown;
        if (Device.dwFrame <= m_requestFrame + save_thumbnail_frames)
            return;
    }
    else
    {
        // the ring closes where the arc was, the outcome shows, a hold, out
        const float close = std::max(look.close, 0.01f);
        const float exitAt = close + (m_failed ? look.holdFailed : look.hold);
        if (t >= exitAt + look.exit)
        {
            m_phase = Phase::Idle;
            m_shown = 0.f;
            return;
        }
        shown = t < exitAt ? m_from + (1.f - m_from) * save_smooth(t / enter) :
                             1.f - save_smooth((t - exitAt) / std::max(look.exit, 0.01f));
        const float closing = save_smooth(t / close);
        angle = m_angle;
        arc = look.arc + (PI_MUL_2 - look.arc) * closing;
        const float outcome = (t - close * 0.5f) / std::max(look.badgeIn, 0.01f);
        badge = outcome > 0.f ? save_pop(outcome) : 0.f;
        if (m_failed)
        {
            failure = closing;
            // a short shudder sideways, dying out
            const float s = (t - close * 0.5f) / std::max(look.shake, 0.01f);
            if (s > 0.f && s < 1.f)
                dx = std::sin(s * PI_MUL_2 * 3.5f) * 4.f * (1.f - s);
        }
        m_shown = shown;
    }

    const float kx = UICore::get_current_kx();
    const float half = look.size * 0.5f;
    const Fvector2 centre{UI_BASE_WIDTH - (look.right + half - (1.f - save_smooth(shown)) * look.slide - dx) * kx, look.y};
    const float opacity = shown * (save_opacity + (1.f - save_opacity) * failure);
    const u32 color = ui::hud_look::Faded(
        save_mix(ui::hud_look::Color("text"), ui::hud_look::Color("bad"), failure), opacity);

    ui::hud_look::Haze(ui::hud_look::Square(centre, look.size * 1.4f), opacity);

    SUIShapeStyle ring = look.ring;
    ring.fill = color;
    ring.fraction = angle;
    ring.gap = arc;
    UIShape::Draw(ui::hud_look::Square(centre, look.size), ring);
    UIShape::Draw(ui::hud_look::Square(centre, look.size * look.maskShare),
        ui::hud_look::Sign(SUIShapeStyle::Kind::GasMask, color));

    if (badge > 0.f)
    {
        const float size = look.size * look.badgeShare;
        const Fvector2 at{centre.x + size * 0.9f * kx, centre.y + size * 0.85f};
        UIShape::Draw(ui::hud_look::Square(at, size * badge),
            ui::hud_look::Sign(m_failed ? SUIShapeStyle::Kind::Cross : SUIShapeStyle::Kind::Check,
                ui::hud_look::Color(m_failed ? "bad" : "good"), opacity));
    }
}
