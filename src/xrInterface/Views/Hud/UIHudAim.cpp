// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Hud/UIHudAim.h"

#include "xrCore/Tuning.h"
#include "xrEngine/Accessibility.h"
#include "xrEngine/CustomHUD.h"
#include "xrInterface/Views/Hud/UIHudLook.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
struct AimLook
{
    float opacity, ring_opacity, shade_reach, shade, name_comes;
    std::array<shared_str, size_t(ui::HudRelation::Enemy) + 1> colors;
    void Read(const Tuning::Section& in)
    {
        in(opacity, "opacity");
        in(ring_opacity, "ring_opacity");
        in(shade_reach, "shade_reach");
        in(shade, "shade", 0.f, 1.f);
        in(name_comes, "name_comes", 0.01f);
        in(colors, "colors");
    }
};
const Tuning::Table<AimLook> g_aim_look{"engine_hud_look_aim"};

constexpr Fvector2 aim_middle{UI_BASE_WIDTH * 0.5f, UI_BASE_HEIGHT * 0.5f};

// So many pixels of the screen in units of its height.
float aim_units(float pixels) { return pixels * UI_BASE_HEIGHT / float(Device.dwHeight); }

// A mark of light with its own thin shade. The rectangle is round the middle, in units of the height.
void draw_aim_box(const Frect& box, float radius, u32 color, u32 line = 0, float border = 0.f)
{
    const float kx = UICore::get_current_kx();
    const auto place = [kx](const Frect& r) -> Frect
    { return {{aim_middle.x + r.lt.x * kx, aim_middle.y + r.lt.y}, {aim_middle.x + r.rb.x * kx, aim_middle.y + r.rb.y}}; };

    SUIShapeStyle mark;
    mark.fill = color;
    mark.line = line;
    mark.border = border;
    mark.radius = radius;
    if (color >> 24)
    {
        const float reach = g_aim_look->shade_reach;
        SUIShapeStyle shade;
        shade.fill = color_rgba(0, 0, 0, u32(color_get_A(color) * g_aim_look->shade));
        shade.radius = radius + reach;
        shade.soft = reach;
        UIShape::Draw(place({{box.lt.x - reach, box.lt.y - reach}, {box.rb.x + reach, box.rb.y + reach}}), shade);
    }
    UIShape::Draw(place(box), mark);
}
} // namespace

CUIHudAim::CUIHudAim() : CUIWindow("CUIHudAim")
{
    SetWndRect(Frect{{0.f, 0.f}, {UI_BASE_WIDTH, UI_BASE_HEIGHT}});
    CUIXml xml;
    xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "ui_hud_aim.xml");
    const auto words = [&](pcstr node)
    {
        auto* const made = xr_new<CUIHudText>(node);
        made->SetAutoDelete(true);
        CUIXmlInit::InitStatic(xml, node, 0, made);
        AttachChild(made);
        return made;
    };
    m_name = words("name");
    m_distance = words("distance");
    m_binder.Bind(ui::hud().aim, this, &CUIHudAim::ShowAim);
}

void CUIHudAim::ShowAim(const ui::HudAim& aim)
{
    Change(m_color, ui::hud_look::Color(g_aim_look->colors[size_t(aim.relation)].c_str()));

    if (aim.name.size() && xr_strcmp(aim.name, m_name->GetText()))
        m_named = Device.fTimeGlobal;
    m_name->SetText(aim.name.c_str());
    m_name->SetTextColor(m_color);
    m_name->Show(aim.name.size() != 0);

    m_distance->Show(aim.metres >= 0);
    if (aim.metres >= 0)
    {
        string32 metres;
        xr_sprintf(metres, StringTable().translate("st_hud_metres").c_str(), aim.metres);
        m_distance->SetText(metres);
        m_distance->SetTextColor(m_color);
    }
}

void CUIHudAim::Update()
{
    m_binder.Show(ui::hud());

    const float name = clampr((Device.fTimeGlobal - m_named) / g_aim_look->name_comes, 0.f, 1.f);
    // Under the distance while both are seen.
    m_name->SetMotion({0.f, m_distance->IsShown() ? m_distance->GetHeight() : 0.f},
        color_rgba(255, 255, 255, u32(iFloor(name * 255.f))));

    const ui::HudCrosshair& crosshair = ui::hud().crosshair;
    float radius = -1.f;
    if (crosshair.shown)
    {
        const float width = float(Device.dwWidth);
        const float spread = _sin(crosshair.spread) * std::abs(Device.mProject.i.x) * width * 0.5f;
        const float nearest = crosshair.nearest * width;
        radius = aim_units(std::floor(nearest + clampr(spread, nearest, crosshair.farthest * width) + 0.5f));
    }
    Change(m_radius, radius);
    Change(m_dot, !!psHUD_Flags.test(HUD_CROSSHAIR_DOT));
    Change(m_ring, !!psHUD_Flags.test(HUD_CROSSHAIR_DYNAMIC));
    Change(m_middle, g_accessibility.middle_dot && ui::hud().alive);
    Change(m_whole, psHUD_Flags.is(HUD_CROSSHAIR | HUD_CROSSHAIR_RT2) && !ui::hud().crosshair_hidden());
    CUIWindow::Update();
}

void CUIHudAim::DrawStrokes(float from, float length) const
{
    const float half = std::max(1.f, aim_units(1.f)) * 0.5f;
    const u32 color = ui::hud_look::Faded(m_color, g_aim_look->opacity);
    const float to = from + length;
    draw_aim_box({{-to, -half}, {-from, half}}, 0.f, color);
    draw_aim_box({{from, -half}, {to, half}}, 0.f, color);
    draw_aim_box({{-half, -to}, {half, -from}}, 0.f, color);
    draw_aim_box({{-half, from}, {half, to}}, 0.f, color);
}

void CUIHudAim::DrawDot(float ring) const
{
    const float dot = std::max(aim_units(1.f), 1.f);
    draw_aim_box({{-dot, -dot}, {dot, dot}}, dot, ui::hud_look::Faded(m_color, g_aim_look->opacity));
    // Where the strokes would begin. With a crosshair that does not move the ring tells nothing.
    if (m_ring && ring > dot)
    {
        draw_aim_box({{-ring, -ring}, {ring, ring}}, ring, 0, ui::hud_look::Faded(m_color, g_aim_look->opacity * g_aim_look->ring_opacity),
            std::max(1.f, aim_units(1.f)));
    }
}

void CUIHudAim::Draw()
{
    const bool crosshair = m_whole && m_radius >= 0.f;
    if (m_middle && !(crosshair && m_dot))
        DrawDot(0.f);
    if (!m_whole)
        return;
    if (crosshair)
    {
        if (m_dot)
            DrawDot(m_radius);
        else
            DrawStrokes(m_radius, aim_units(ui::hud().crosshair->length * float(Device.dwWidth)));
    }
    CUIWindow::Draw();
}
