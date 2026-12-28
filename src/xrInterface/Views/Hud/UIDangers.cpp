// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Hud/UIDangers.h"

#include "xrEngine/Accessibility.h"
#include "xrInterface/Views/Hud/UIHudLook.h"

int g_dar_damage_indicator = 1;

namespace
{
// Units of the interface, 768 to the height of the screen.
constexpr float danger_ring = 168.f;
constexpr float danger_grenade = 20.f;
// Hits whose sides are closer than this make one arc.
constexpr float danger_merge = 0.45f; // radians
constexpr size_t danger_marks = 8;

constexpr float sound_ring = 206.f;
constexpr float sound_sign = 22.f;
constexpr float sound_life = 1.6f; // seconds

float sound_age(const ui::HudSound& sound) { return float(Device.dwTimeContinual - sound.told) * 0.001f; }

SUIShapeStyle::Kind sound_look(ui::HudSoundKind kind)
{
    using Kind = SUIShapeStyle::Kind;
    static constexpr Kind looks[] = {Kind::Crosshair, Kind::Burst, Kind::Bullet, Kind::Paw, Kind::Talk, Kind::Runner, Kind::Sound};
    static_assert(std::size(looks) == size_t(ui::HudSoundKind::Count));
    return looks[size_t(kind)];
}

// A scratch reads faint and quick, a quarter of the health bright and lasting.
float danger_strength(float lost) { return clampr(0.4f + lost * 2.5f, 0.f, 1.f); }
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
    Fvector2 from{hit.from.x, hit.from.z};
    const float length = from.magnitude();
    // Straight from above or below: there is no side to show.
    if (length < 0.05f || hit.lost <= 0.f)
        return;
    from.div(length);

    const float now = Device.fTimeGlobal;
    const float strength = danger_strength(hit.lost);
    const float life = 0.9f + 1.4f * strength;
    for (SMark& mark : m_marks)
    {
        if (std::acos(clampr(mark.from.dotproduct(from), -1.f, 1.f)) > danger_merge)
            continue;
        // It lights up anew, as strong as the stronger hit, towards the newer side.
        const float left = clampr(1.f - (now - mark.start) / mark.life, 0.f, 1.f);
        mark.from.add(from).normalize_safe();
        mark.strength = std::max(mark.strength * left, strength);
        mark.life = std::max(mark.life, life);
        mark.start = now;
        return;
    }
    if (m_marks.size() >= danger_marks)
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
    const bool heard = g_accessibility.sounds && std::ranges::any_of(sounds, [](const auto& row) { return sound_age(row.value) < sound_life; });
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

    for (const SMark& mark : m_marks)
    {
        // Full at once, held for a moment, then gone softly.
        const float gone = (Device.fTimeGlobal - mark.start) / mark.life;
        const float fade = gone < 0.15f ? 1.f : std::max(1.f - (gone - 0.15f) / 0.85f, 0.f);
        const float opacity = (0.45f + 0.5f * mark.strength) * fade * fade;

        SUIShapeStyle arc = look;
        arc.fraction = std::atan2(mark.from.dotproduct(right), mark.from.dotproduct(forward));
        // A harder hit is wider and its ticks are longer.
        arc.gap = look.gap * (0.6f + 0.4f * mark.strength);
        arc.border = look.border * (0.25f + 0.75f * mark.strength);
        arc.fill = ui::hud_look::Faded(look.fill, opacity);
        arc.line = ui::hud_look::Faded(look.line, opacity);
        // The shader lays the middle of the arc so far inside of its box as the arc is thick.
        UIShape::Draw(ui::hud_look::Square({UI_BASE_WIDTH * 0.5f, UI_BASE_HEIGHT * 0.5f}, (danger_ring + arc.border) * 2.f), arc);
    }
}

void CUIDangers::DrawGrenades(const Fvector2& forward, const Fvector2& right) const
{
    const auto& grenades = ui::hud().grenades.Rows();
    if (grenades.empty())
        return;
    const SUIShapeStyle sign =
        ui::hud_look::Sign(SUIShapeStyle::Kind::Grenade, ui::hud_look::Color("warn"));
    for (const auto& row : grenades)
    {
        const Fvector2 to{-_sin(row.value.heading), _cos(row.value.heading)};
        const Fvector2 centre{UI_BASE_WIDTH * 0.5f + danger_ring * to.dotproduct(right) * UICore::get_current_kx(),
            UI_BASE_HEIGHT * 0.5f - danger_ring * to.dotproduct(forward)};
        UIShape::Draw(ui::hud_look::Square(centre, danger_grenade), sign);
    }
}

void CUIDangers::DrawSounds(const Fvector2& forward, const Fvector2& right) const
{
    for (const auto& row : ui::hud().sounds.Rows())
    {
        const ui::HudSound& sound = row.value;
        const float left = 1.f - sound_age(sound) / sound_life;
        Fvector2 to{sound.place.x - Device.vCameraPosition.x, sound.place.z - Device.vCameraPosition.z};
        const float away = to.magnitude();
        if (left <= 0.f || away < EPS_L)
            continue;
        to.div(away);

        // A nearer one is larger and brighter; it goes softly.
        const float near_by = 0.55f + 0.45f * sound.loud;
        const float opacity = near_by * std::min(left * 1.6f, 1.f);
        const bool dangerous = sound.kind <= ui::HudSoundKind::LastDangerous;
        const Fvector2 centre{UI_BASE_WIDTH * 0.5f + sound_ring * to.dotproduct(right) * UICore::get_current_kx(),
            UI_BASE_HEIGHT * 0.5f - sound_ring * to.dotproduct(forward)};
        UIShape::Draw(ui::hud_look::Square(centre, sound_sign * near_by),
            ui::hud_look::Sign(sound_look(sound.kind), ui::hud_look::Color(dangerous ? "warn" : "text"), opacity));
    }
}
