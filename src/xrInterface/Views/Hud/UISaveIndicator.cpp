// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Hud/UISaveIndicator.h"

#include "xrInterface/Model/Hud.h"
#include "xrInterface/Views/Hud/UIHudLook.h"
#include "xrInterface/Views/Kit/TunedLook.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
struct SaveSign
{
    float right, y, size, slide, mask, badge, arc, enter, spin, close, badge_in, shake, hold, hold_failed, exit;
    u32 grace;
    float opacity, overshoot, outcome_from, shudder_turns, shudder, haze;
    Fvector2 badge_at;
    SUIShapeStyle::Kind sign{}, done_sign{}, failed_sign{};
    shared_str color, done_color, failed_color;
    void Read(const Tuning::Section& in)
    {
        in(right, "right");
        in(y, "y");
        in(size, "size");
        in(slide, "slide");
        in(mask, "mask");
        in(badge, "badge");
        in(arc, "arc");
        in(enter, "enter");
        in(spin, "spin");
        in(close, "close");
        in(badge_in, "badge_in");
        in(shake, "shake");
        in(hold, "hold");
        in(hold_failed, "hold_failed");
        in(exit, "exit");
        in(grace, "grace");
        in(opacity, "opacity", 0.f, 1.f);
        in(overshoot, "overshoot");
        in(outcome_from, "outcome_from");
        in(shudder_turns, "shudder_turns");
        in(shudder, "shudder");
        in(haze, "haze");
        in(badge_at, "badge_at");
        ui::tuned::Sign(in, sign, "sign");
        ui::tuned::Sign(in, done_sign, "done_sign");
        ui::tuned::Sign(in, failed_sign, "failed_sign");
        in(color, "color");
        in(done_color, "done_color");
        in(failed_color, "failed_color");
    }
};
const Tuning::Table<SaveSign> g_save_sign{"engine_save_sign"};

// the frames the save's thumbnail is taken from must not carry the sign
constexpr u32 save_thumbnail_frames = 2;

float save_smooth(float x)
{
    x = std::clamp(x, 0.f, 1.f);
    return x * x * (3.f - 2.f * x);
}

// past 1 and back: the tick pops instead of growing
float save_pop(float x)
{
    x = std::clamp(x, 0.f, 1.f) - 1.f;
    const float overshoot = g_save_sign->overshoot;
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

    const SaveSign& tuned = *g_save_sign;
    CUIXml xml;
    const bool laid = xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "ui_save_indicator.xml", false);
    const auto read = [&](pcstr name, float& value, float otherwise)
    { value = laid ? xml.ReadAttribFlt("save_indicator", 0, name, otherwise) : otherwise; };
    read("right", m_look.right, tuned.right);
    read("y", m_look.y, tuned.y);
    read("size", m_look.size, tuned.size);
    read("slide", m_look.slide, tuned.slide);
    read("mask", m_look.maskShare, tuned.mask);
    read("badge", m_look.badgeShare, tuned.badge);
    read("arc", m_look.arc, tuned.arc);
    read("enter", m_look.enter, tuned.enter);
    read("spin", m_look.spin, tuned.spin);
    read("close", m_look.close, tuned.close);
    read("badge_in", m_look.badgeIn, tuned.badge_in);
    read("shake", m_look.shake, tuned.shake);
    read("hold", m_look.hold, tuned.hold);
    read("hold_failed", m_look.holdFailed, tuned.hold_failed);
    read("exit", m_look.exit, tuned.exit);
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
    const SaveSign& tuned = *g_save_sign;

    const u32 now = Device.dwTimeContinual;
    if (m_phase == Phase::Saving)
    {
        const bool inFlight = ui::hud().saving() || now - m_requestedAt < m_holdMs ||
            (!m_finished && now - m_requestedAt < tuned.grace);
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
        const float outcome = (t - close * tuned.outcome_from) / std::max(look.badgeIn, 0.01f);
        badge = outcome > 0.f ? save_pop(outcome) : 0.f;
        if (m_failed)
        {
            failure = closing;
            // a short shudder sideways, dying out
            const float s = (t - close * tuned.outcome_from) / std::max(look.shake, 0.01f);
            if (s > 0.f && s < 1.f)
                dx = std::sin(s * PI_MUL_2 * tuned.shudder_turns) * tuned.shudder * (1.f - s);
        }
        m_shown = shown;
    }

    const float kx = UICore::get_current_kx();
    const float half = look.size * 0.5f;
    const Fvector2 centre{UI_BASE_WIDTH - (look.right + half - (1.f - save_smooth(shown)) * look.slide - dx) * kx, look.y};
    const float opacity = shown * (tuned.opacity + (1.f - tuned.opacity) * failure);
    const u32 plain = ui::hud_look::Color(tuned.color.c_str()), bad = ui::hud_look::Color(tuned.failed_color.c_str());
    const u32 color = ui::hud_look::Faded(save_mix(plain, bad, failure), opacity);

    ui::hud_look::Haze(ui::hud_look::Square(centre, look.size * tuned.haze), opacity);

    SUIShapeStyle ring = look.ring;
    ring.fill = color;
    ring.fraction = angle;
    ring.gap = arc;
    UIShape::Draw(ui::hud_look::Square(centre, look.size), ring);
    UIShape::Draw(ui::hud_look::Square(centre, look.size * look.maskShare),
        ui::hud_look::Sign(tuned.sign, color));

    if (badge > 0.f)
    {
        const float size = look.size * look.badgeShare;
        const Fvector2 at{centre.x + size * tuned.badge_at.x * kx, centre.y + size * tuned.badge_at.y};
        UIShape::Draw(ui::hud_look::Square(at, size * badge),
            ui::hud_look::Sign(m_failed ? tuned.failed_sign : tuned.done_sign,
                m_failed ? bad : ui::hud_look::Color(tuned.done_color.c_str()), opacity));
    }
}
