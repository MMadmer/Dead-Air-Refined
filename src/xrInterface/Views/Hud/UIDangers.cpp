// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Hud/UIDangers.h"

#include "xrEngine/Accessibility.h"
#include "xrInterface/Views/Hud/UIHudLook.h"
#include "xrInterface/Views/Kit/TunedLook.h"

int g_dar_damage_indicator = 1;

namespace
{
struct DangerLook
{
    float ring, grenade, merge, side_from, strength, strength_by_loss, life, life_by_strength, held;
    float opacity, opacity_by_strength, width, width_by_strength, ticks, ticks_by_strength;
    u32 marks;
    SUIShapeStyle::Kind grenade_sign{};
    shared_str grenade_color;
    void Read(const Tuning::Section& in)
    {
        in(ring, "ring");
        in(merge, "merge");
        in(marks, "marks", 1);
        in(side_from, "side_from", EPS);
        in(strength, "strength");
        in(strength_by_loss, "strength_by_loss");
        in(life, "life", 0.01f);
        in(life_by_strength, "life_by_strength", 0.f);
        in(held, "held", 0.f, 0.99f);
        in(opacity, "opacity");
        in(opacity_by_strength, "opacity_by_strength");
        in(width, "width");
        in(width_by_strength, "width_by_strength");
        in(ticks, "ticks");
        in(ticks_by_strength, "ticks_by_strength");
        in(grenade, "grenade");
        ui::tuned::Sign(in, grenade_sign, "grenade_sign");
        in(grenade_color, "grenade_color");
    }
};
const Tuning::Table<DangerLook> g_danger_look{"engine_hud_look_dangers"};

struct SoundLook
{
    float ring, size, life, strength, strength_by_loudness, fade;
    shared_str color, dangerous_color;
    std::array<SUIShapeStyle::Kind, size_t(ui::HudSoundKind::Count)> signs{};
    void Read(const Tuning::Section& in)
    {
        in(ring, "ring");
        in(size, "size");
        in(life, "life", 0.01f);
        in(strength, "strength");
        in(strength_by_loudness, "strength_by_loudness");
        in(fade, "fade");
        in(color, "color");
        in(dangerous_color, "dangerous_color");
        constexpr pcstr kinds[] = {"shot", "blast", "bullet", "beast", "voice", "step", "thing"};
        static_assert(std::size(kinds) == size_t(ui::HudSoundKind::Count));
        for (size_t i = 0; i < std::size(kinds); ++i)
            ui::tuned::Sign(in, signs[i], kinds[i]);
    }
};
const Tuning::Table<SoundLook> g_sound_look{"engine_hud_look_sounds"};

float sound_age(const ui::HudSound& sound) { return float(Device.dwTimeContinual - sound.told) * 0.001f; }

// A light hit reads faint and quick, a heavy one bright and lasting.
float danger_strength(float lost)
{
    return clampr(g_danger_look->strength + lost * g_danger_look->strength_by_loss, 0.f, 1.f);
}
} // namespace

CUIDangers::CUIDangers() : CUIWindow("CUIDangers")
{
    SetWndRect(Frect{{0.f, 0.f}, {UI_BASE_WIDTH, UI_BASE_HEIGHT}});
    ui::Hud& hud = ui::hud();
    if (!hud.hits.Empty())
        m_last = hud.hits[hud.hits.Size() - 1].number;
    m_binder.Watch(hud.grenades, [this] { Stale(); });
    m_binder.Watch(hud.sounds, [this] { Stale(); });
    m_binder.Watch(hud.hits, [this, &hud]
    {
        for (const auto& row : hud.hits.Rows())
        {
            if (row.value.number <= m_last)
                continue;
            m_last = row.value.number;
            Add(row.value);
        }
    });
}

void CUIDangers::Add(const ui::HudHit& hit)
{
    const DangerLook& tuned = *g_danger_look;
    Fvector2 from{hit.from.x, hit.from.z};
    const float length = from.magnitude();
    // Straight from above or below: there is no side to show.
    if (length < tuned.side_from || hit.lost <= 0.f)
        return;
    from.div(length);

    const float now = Device.fTimeGlobal;
    const float strength = danger_strength(hit.lost);
    const float life = tuned.life + tuned.life_by_strength * strength;
    for (SMark& mark : m_marks)
    {
        if (std::acos(clampr(mark.from.dotproduct(from), -1.f, 1.f)) > tuned.merge)
            continue;
        // It lights up anew, as strong as the stronger hit, towards the newer side.
        const float left = clampr(1.f - (now - mark.start) / mark.life, 0.f, 1.f);
        mark.from.add(from).normalize_safe();
        mark.strength = std::max(mark.strength * left, strength);
        mark.life = std::max(mark.life, life);
        mark.start = now;
        return;
    }
    if (m_marks.size() >= tuned.marks)
        m_marks.erase(m_marks.begin());
    m_marks.push_back({from, strength, now, life});
}

void CUIDangers::Update()
{
    m_binder.Show(ui::hud());
    if (!g_dar_damage_indicator)
        m_marks.clear();
    std::erase_if(m_marks, [](const SMark& mark) { return Device.fTimeGlobal - mark.start >= mark.life; });

    // They turn with the look, and a mark goes with the time.
    const auto& sounds = ui::hud().sounds.Rows();
    const bool heard = g_accessibility.sounds &&
        std::ranges::any_of(sounds, [](const auto& row) { return sound_age(row.value) < g_sound_look->life; });
    const bool any = !m_marks.empty() || heard || !ui::hud().grenades.Empty();
    const Fvector2 look{Device.vCameraDirection.x, Device.vCameraDirection.z};
    if (any != m_any || (any && !look.similar(m_look)) || ((!m_marks.empty() || heard) && Device.fTimeGlobal != m_time))
        Stale();
    m_any = any;
    m_look = look;
    m_time = Device.fTimeGlobal;
    CUIWindow::Update();
}

void CUIDangers::Draw()
{
    Fvector2 forward{Device.vCameraDirection.x, Device.vCameraDirection.z};
    if (forward.magnitude() < EPS_L)
        forward.set(0.f, 1.f);
    forward.normalize();
    const Fvector2 right{forward.y, -forward.x};
    DrawArcs(forward, right);
    DrawGrenades(forward, right);
    if (g_accessibility.sounds)
        DrawSounds(forward, right);
}

void CUIDangers::DrawArcs(const Fvector2& forward, const Fvector2& right) const
{
    if (m_marks.empty())
        return;
    SUIShapeStyle look;
    if (const SUIShapeSkin* const skin = UITheme::Skin("damage_arc"))
        look = skin->looks[SUIShapeSkin::Normal];
    look.kind = SUIShapeStyle::Kind::HitArc;
    const DangerLook& tuned = *g_danger_look;

    for (const SMark& mark : m_marks)
    {
        // Full at once, held for a moment, then gone softly.
        const float gone = (Device.fTimeGlobal - mark.start) / mark.life;
        const float fade = gone < tuned.held ? 1.f : std::max(1.f - (gone - tuned.held) / (1.f - tuned.held), 0.f);
        const float opacity = (tuned.opacity + tuned.opacity_by_strength * mark.strength) * fade * fade;

        SUIShapeStyle arc = look;
        arc.fraction = std::atan2(mark.from.dotproduct(right), mark.from.dotproduct(forward));
        // A harder hit is wider and its ticks are longer.
        arc.gap = look.gap * (tuned.width + tuned.width_by_strength * mark.strength);
        arc.border = look.border * (tuned.ticks + tuned.ticks_by_strength * mark.strength);
        arc.fill = ui::hud_look::Faded(look.fill, opacity);
        arc.line = ui::hud_look::Faded(look.line, opacity);
        // The shader lays the middle of the arc so far inside of its box as the arc is thick.
        UIShape::Draw(ui::hud_look::Square({UI_BASE_WIDTH * 0.5f, UI_BASE_HEIGHT * 0.5f}, (tuned.ring + arc.border) * 2.f), arc);
    }
}

void CUIDangers::DrawGrenades(const Fvector2& forward, const Fvector2& right) const
{
    const auto& grenades = ui::hud().grenades.Rows();
    if (grenades.empty())
        return;
    const DangerLook& tuned = *g_danger_look;
    const SUIShapeStyle sign = ui::hud_look::Sign(tuned.grenade_sign, ui::hud_look::Color(tuned.grenade_color.c_str()));
    for (const auto& row : grenades)
    {
        const Fvector2 to{-_sin(row.value.heading), _cos(row.value.heading)};
        const Fvector2 centre{UI_BASE_WIDTH * 0.5f + tuned.ring * to.dotproduct(right) * UICore::get_current_kx(),
            UI_BASE_HEIGHT * 0.5f - tuned.ring * to.dotproduct(forward)};
        UIShape::Draw(ui::hud_look::Square(centre, tuned.grenade), sign);
    }
}

void CUIDangers::DrawSounds(const Fvector2& forward, const Fvector2& right) const
{
    const SoundLook& tuned = *g_sound_look;
    for (const auto& row : ui::hud().sounds.Rows())
    {
        const ui::HudSound& sound = row.value;
        const float left = 1.f - sound_age(sound) / tuned.life;
        Fvector2 to{sound.place.x - Device.vCameraPosition.x, sound.place.z - Device.vCameraPosition.z};
        const float away = to.magnitude();
        if (left <= 0.f || away < EPS_L)
            continue;
        to.div(away);

        // A nearer one is larger and brighter; it goes softly.
        const float near_by = tuned.strength + tuned.strength_by_loudness * sound.loud;
        const float opacity = near_by * std::min(left * tuned.fade, 1.f);
        const bool dangerous = sound.kind <= ui::HudSoundKind::LastDangerous;
        const Fvector2 centre{UI_BASE_WIDTH * 0.5f + tuned.ring * to.dotproduct(right) * UICore::get_current_kx(),
            UI_BASE_HEIGHT * 0.5f - tuned.ring * to.dotproduct(forward)};
        UIShape::Draw(ui::hud_look::Square(centre, tuned.size * near_by),
            ui::hud_look::Sign(tuned.signs[size_t(sound.kind)],
                ui::hud_look::Color((dangerous ? tuned.dangerous_color : tuned.color).c_str()), opacity));
    }
}
