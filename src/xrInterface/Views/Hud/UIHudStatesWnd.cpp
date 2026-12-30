// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Hud/UIHudStatesWnd.h"

#include "xrInterface/Views/Hud/UIHudLook.h"
#include "xrInterface/Views/Items/UIItemPicture.h"
#include "xrInterface/Views/Kit/Icons.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/FontManager/FontManager.h"
#include "xrUICore/ProgressBar/UIProgressBar.h"
#include "xrUICore/ProgressBar/UIProgressShape.h"
#include "xrUICore/Static/UILanimController.h"
#include "xrUICore/XML/UITextureMaster.h"
#include "xrUICore/XML/xrUIXmlParser.h"
#include "xrUICore/arrow/ui_arrow.h"

namespace
{
constexpr float vital_fades = 0.5f;  // seconds
constexpr float vital_half = 0.5f;   // with less of it left it stays
constexpr float vital_low = 0.25f;   // of the health: it is red
constexpr float vital_spent = 0.95f; // what is not whole lacks a mark of the scale at least

struct SRoundCount
{
    string16 text{};
    explicit SRoundCount(int count)
    {
        if (count == ui::HudWeapon::Unlimited)
            xr_strcpy(text, "--");
        else if (count != ui::HudWeapon::None)
            xr_sprintf(text, "%d", count);
    }
};
} // namespace

// How many rounds one pull of the trigger takes, as cartridges; the row of one that does not stop runs out.
class CUIHudStatesWnd::FireMode final : public CUIStatic
{
public:
    using CUIStatic::CUIStatic;

    void Tell(int burst) { Change(m_burst, burst); }

    void DrawTexture() override
    {
        if (m_burst == ui::HudWeapon::None || !m_burst)
            return;
        constexpr float endless[] = {1.f, 0.75f, 0.5f, 0.3f};
        const bool stops = m_burst != ui::HudWeapon::Unlimited;
        const int count = stops ? std::min(m_burst, 4) : int(std::size(endless));

        Frect place;
        GetAbsoluteRect(place);
        const float high = place.height(), step = high * 0.5f * UICore::get_current_kx();
        const u32 color = GetTextColor();
        for (int i = 0; i < count; ++i)
        {
            const Fvector2 centre{place.rb.x - step * (float(count - i) - 0.5f), place.lt.y + high * 0.5f};
            UIShape::Draw(ui::hud_look::Square(centre, high),
                ui::hud_look::Sign(SUIShapeStyle::Kind::Bullet, color, stops ? 1.f : endless[i]));
        }
    }

private:
    int m_burst{ui::HudWeapon::None};
};

CUIHudStatesWnd::CUIHudStatesWnd() : CUIWindow("CUIHudStatesWnd") { StayAwake(true); }

void CUIHudStatesWnd::InitFromXml(CUIXml& xml, pcstr path)
{
    CUIXmlInit::InitWindow(xml, path, 0, this);
    const XML_NODE stored_root = xml.GetLocalRoot();
    xml.SetLocalRoot(xml.NavigateToNode(path, 0));

    UIHelper::CreateStatic(xml, "back", this, false);
    UIHelper::CreateStatic(xml, "back_v", this, false);
    if (xml.NavigateToNode("arrow"))
    {
        m_arrow = xr_new<UI_Arrow>();
        m_arrow->init_from_xml(xml, "arrow", this);
    }
    if (xml.NavigateToNode("arrow_shadow"))
    {
        m_arrow_shadow = xr_new<UI_Arrow>();
        m_arrow_shadow->init_from_xml(xml, "arrow_shadow", this);
    }
    UIHelper::CreateStatic(xml, "back_over_arrow", this, false);

    m_health.group = UIHelper::CreateStatic(xml, "static_health", this, false);
    m_stamina.group = UIHelper::CreateStatic(xml, "static_stamina", this, false);
    m_armor_group = UIHelper::CreateStatic(xml, "static_armor", this, false);
    const bool grouped = m_health.group && (m_armor_group || xml.ReadAttrib("static_health", 0, "fade", nullptr));
    InitVital(xml, m_health, "static_health", "progress_bar_health", grouped ? static_cast<CUIWindow*>(m_health.group) : this);
    InitVital(xml, m_stamina, "static_stamina", "progress_bar_stamina", m_stamina.group ? static_cast<CUIWindow*>(m_stamina.group) : this);
    m_armor = UIHelper::CreateProgressBar(xml, "progress_bar_armor", grouped && m_armor_group ? static_cast<CUIWindow*>(m_armor_group) : this,
        false);
    if (!m_armor || !m_armor_group)
    {
        R_ASSERT3(!m_armor && !m_armor_group, "Please, provide both [static_armor] and [progress_bar_armor] tags in xml file",
            xml.m_xml_file_name);
    }

    for (const pcstr node : {"resist_back_rad", "resist_back_fire", "resist_back_acid", "resist_back_psi"})
        UIHelper::CreateStatic(xml, node, this, false);
    InitHazard(xml, ui::HudHazard::Radiation, "indik_rad", "ui_inGame2_triangle_Radiation_");
    InitHazard(xml, ui::HudHazard::Fire, "indik_fire", "ui_inGame2_triangle_Fire_");
    InitHazard(xml, ui::HudHazard::Acid, "indik_acid", "ui_inGame2_triangle_Biological_");
    InitHazard(xml, ui::HudHazard::Psi, "indik_psi", "ui_inGame2_triangle_Psy_");
    m_danger_animation = xml.NavigateToNode("indik_rad") ? xml.ReadAttrib("indik_rad", 0, "light_anim", "") : "";

    InitWeapon(xml);

    m_radiation = UIHelper::CreateProgressShape(xml, "progress", this, false);
    m_bleeding = UIHelper::CreateStatic(xml, "bleeding", this, false);
    xml.SetLocalRoot(stored_root);

    ui::Hud& hud = ui::hud();
    m_binder.Bind(hud.told, this, &CUIHudStatesWnd::ShowTold);
    m_binder.Bind(hud.hurts, [this](u32)
    {
        // not of a view that has shown nothing yet
        if (m_health.value >= 0.f)
            m_health.changed = Device.fTimeGlobal;
    });
    m_binder.Bind(hud.health, this, &CUIHudStatesWnd::ShowHealth);
    m_binder.Bind(hud.stamina, [this](float stamina) { ShowVital(m_stamina, stamina, false); });
    m_binder.Bind(hud.armor, this, &CUIHudStatesWnd::ShowArmor);
    m_binder.Bind(hud.weapon, [this](const std::optional<ui::HudWeapon>&) { ShowWeapon(); });
    m_binder.Bind(hud.hazards, this, &CUIHudStatesWnd::ShowHazards);
    m_binder.Bind(hud.bleeds, [this](bool bleeds)
    {
        if (m_bleeding)
            m_bleeding->Show(bleeds);
    });
    m_binder.Bind(hud.radiation, [this](float dose)
    {
        if (m_radiation)
            m_radiation->SetPos(dose);
    });
}

void CUIHudStatesWnd::InitVital(CUIXml& xml, SVital& vital, pcstr group, pcstr bar, CUIWindow* parent)
{
    vital.bar = UIHelper::CreateProgressBar(xml, bar, parent, false);
    if (vital.bar)
        vital.bar_color = vital.bar->m_UIProgressItem.GetTextureColor();
    if (!vital.group)
        return;
    vital.hold = xml.ReadAttribFlt(group, 0, "fade", 0.f);
    vital.faded = xml.ReadAttribFlt(group, 0, "faded", 0.f);
    vital.opacity = xml.ReadAttribFlt(group, 0, "opacity", 1.f);
    vital.seen = vital.hold > 0.f ? 0.f : 1.f;

    string64 sign;
    strconcat(sign, group, ":sign");
    vital.sign = UIHelper::CreateStatic(xml, sign, vital.group, false);
    if (vital.sign)
        vital.sign_color = vital.sign->GetTextureColor();
}

void CUIHudStatesWnd::InitWeapon(CUIXml& xml)
{
    CUIStatic* const group = UIHelper::CreateStatic(xml, "static_weapon", this, false);
    CUIWindow* const corner = group ? group : static_cast<CUIWindow*>(this);
    // Without "whole" the group holds the picture and the row "n/m" alone, as it always did.
    CUIWindow* const parent = group && xml.ReadAttribInt("static_weapon", 0, "whole", 0) ? corner : this;

    m_ammo = UIHelper::CreateStatic(xml, "static_ammo", corner, false);
    m_rounds = UIHelper::CreateStatic(xml, "static_cur_ammo", parent, false);
    if (m_rounds)
        m_rounds_color = m_rounds->GetTextColor();
    m_kinds[0] = UIHelper::CreateStatic(xml, "static_fmj_ammo", parent, false);
    m_kinds[1] = UIHelper::CreateStatic(xml, "static_ap_ammo", parent, false);
    m_kinds[2] = UIHelper::CreateStatic(xml, "static_third_ammo", parent, false);
    m_grenades = UIHelper::CreateStatic(xml, "static_grenade", parent, false);
    m_jammed = UIHelper::CreateStatic(xml, "static_jammed", parent, false);

    if (xml.NavigateToNode("static_fire_mode") && xml.ReadAttribInt("static_fire_mode", 0, "signs", 0))
    {
        m_fire_signs = xr_new<FireMode>("static_fire_mode");
        m_fire_signs->SetAutoDelete(true);
        CUIXmlInit::InitStatic(xml, "static_fire_mode", 0, m_fire_signs);
        parent->AttachChild(m_fire_signs);
    }
    else
        m_fire_mode = UIHelper::CreateStatic(xml, "static_fire_mode", parent, false);

    if (xml.NavigateToNode("static_wpn_icon"))
    {
        m_icon = xr_new<CUIItemIcon>("static_wpn_icon");
        m_icon->SetAutoDelete(true);
        CUIXmlInit::InitStatic(xml, "static_wpn_icon", 0, m_icon);
        corner->AttachChild(m_icon);
        m_icon_cell = xml.ReadAttribFlt("static_wpn_icon", 0, "cell", 0.f);
        m_icon_gap = xml.ReadAttribFlt("static_wpn_icon", 0, "gap", 0.f);
        m_icon_right = m_icon->GetWndRect().rb.x;
    }
}

void CUIHudStatesWnd::InitHazard(CUIXml& xml, ui::HudHazard hazard, pcstr node, pcstr texture)
{
    SHazard& shown = m_hazards[size_t(hazard)];
    shown.icon = UIHelper::CreateStatic(xml, node, this, false);
    if (!shown.icon)
        return;
    shown.color = shown.icon->GetTextureColor();

    constexpr pcstr colors[] = {"white", "green", "yellow", "red"};
    static_assert(std::size(colors) == std::tuple_size_v<decltype(shown.textures)>);
    for (size_t degree = 0; degree < std::size(colors); ++degree)
    {
        string256 name;
        strconcat(name, texture, colors[degree]);
        if (CUITextureMaster::ItemExist(name))
            shown.textures[degree] = name;
    }
}

void CUIHudStatesWnd::ShowTold(bool told)
{
    for (const SVital* const vital : {&m_health, &m_stamina})
    {
        if (vital->bar)
            vital->bar->Show(told);
        if (vital->sign)
            vital->sign->Show(told);
    }
    ShowWeapon();
}

void CUIHudStatesWnd::ShowVital(SVital& vital, float value, bool warns)
{
    if (vital.value >= 0.f && value != vital.value)
        vital.changed = Device.fTimeGlobal;
    vital.value = value;
    if (!vital.bar)
        return;
    vital.bar->SetProgressPos(iCeil((value < 1.f ? std::min(value, vital_spent) : value) * 100.f * 35.f) / 35.f);
    if (vital.hold <= 0.f)
        return;
    const u32 bad = ui::hud_look::Color("damage");
    vital.bar->m_UIProgressItem.SetTextureColor(warns ? bad : vital.bar_color);
    if (vital.sign)
        vital.sign->SetTextureColor(warns ? bad : vital.sign_color);
}

void CUIHudStatesWnd::ShowHealth(float health)
{
    ShowVital(m_health, health, health < vital_low);
    if (std::abs(health - m_last_health) <= ui::hud().health_blink)
        return;
    m_last_health = health;
    if (m_health.bar)
        m_health.bar->m_UIProgressItem.ResetColorAnimation();
}

void CUIHudStatesWnd::FadeVital(SVital& vital, bool bad)
{
    if (vital.hold <= 0.f || !vital.group)
        return;
    bool seen = vital.value < vital_half || Device.fTimeGlobal - vital.changed < vital.hold;
    switch (EHudVitals(g_hud_vitals))
    {
    case EHudVitals::Always: seen = true; break;
    case EHudVitals::ByKey: seen = ui::hud().tasks_shown; break;
    case EHudVitals::Never: seen = false; break;
    default: break;
    }
    const float to = seen ? 1.f : EHudVitals(g_hud_vitals) == EHudVitals::Needed ? vital.faded : 0.f;
    const float step = Device.fTimeDelta / vital_fades;
    vital.seen = to > vital.seen ? std::min(vital.seen + step, to) : std::max(vital.seen - step, to);
    // What is left of a badly hurt man is as bright as it can be.
    const float opacity = vital.seen * (bad ? 1.f : vital.opacity);
    vital.group->SetMotion({}, color_rgba(255, 255, 255, u32(iFloor(opacity * 255.f + 0.5f))));
}

void CUIHudStatesWnd::ShowArmor(float condition)
{
    if (!m_armor || !m_armor_group)
        return;
    const bool worn = condition >= 0.f;
    m_armor_group->Show(worn);
    m_armor->Show(worn);
    if (worn)
        m_armor->SetProgressPos(condition * 100.f);
}

void CUIHudStatesWnd::ShowWeapon()
{
    const std::optional<ui::HudWeapon>& held = ui::hud().weapon;
    const bool shown = held && ui::hud().told;
    const ui::HudWeapon weapon = shown ? *held : ui::HudWeapon{};
    const auto tell = [shown](CUIStatic* place, pcstr text)
    {
        if (!place)
            return;
        place->Show(shown);
        place->SetText(text);
    };
    // The brighter one is what fires.
    const auto color = [](bool fires) { return color_rgba(238, 155, 23, fires ? 255 : 150); };

    ShowIcon(weapon.icon);
    tell(m_rounds, SRoundCount(weapon.rounds).text);
    if (m_jammed)
    {
        m_jammed->Show(weapon.jammed);
        if (m_rounds)
            m_rounds->SetTextColor(weapon.jammed || weapon.rounds == 0 ? ui::hud_look::Color("bad") : m_rounds_color);
    }
    if (m_fire_signs)
        m_fire_signs->Tell(weapon.jammed ? ui::HudWeapon::None : weapon.burst);
    tell(m_fire_mode, weapon.jammed ? "X" : weapon.burst == ui::HudWeapon::Unlimited ? "A" : SRoundCount(weapon.burst).text);

    for (int kind = 0; kind < int(std::size(m_kinds)); ++kind)
    {
        tell(m_kinds[kind], SRoundCount(weapon.kinds[kind]).text);
        if (m_kinds[kind])
            m_kinds[kind]->SetTextColor(color(kind == weapon.kind));
    }
    tell(m_grenades, weapon.grenades ? SRoundCount(weapon.grenades).text : "X");
    if (m_grenades)
        m_grenades->SetTextColor(color(weapon.launcher));

    if (!m_ammo)
        return;
    const bool counted = weapon.rounds != ui::HudWeapon::None && weapon.total != ui::HudWeapon::None;
    m_ammo->Show(counted);
    if (!counted)
        return;
    string64 text;
    strconcat(text, SRoundCount(weapon.rounds).text, "/", SRoundCount(weapon.total).text);
    m_ammo->SetText(text);
    const bool narrow = UICore::is_widescreen() || xr_strlen(text) > 5;
    m_ammo->SetFont(narrow ? UI().Font().pFontGraffiti22Russian : UI().Font().pFontGraffiti32Russian);
}

void CUIHudStatesWnd::ShowIcon(const std::optional<ui::ItemView>& icon)
{
    if (!m_icon)
        return;
    m_icon->Show(icon.has_value());
    if (icon)
        m_icon->Show(*icon);

    const float kx = UICore::get_current_kx();
    const Ivector2 cells = icon ? icon->icon.size : Ivector2{0, 0};
    if (m_icon_cell <= 0.f)
    {
        // As the layouts of the original have it: four fifths of the picture, a long one no longer than a cell and a half.
        constexpr float cell = INV_GRID_HEIGHT * 0.8f, longest = INV_GRID_WIDTH * 1.5f;
        if (icon)
            m_icon->SetWndSize({(cells.x > 2 ? longest : float(cells.x) * cell) * kx, float(cells.y) * cell});
        return;
    }

    const float width = float(cells.x) * m_icon_cell * kx;
    Frect place = m_icon->GetWndRect();
    place.lt.x = m_icon_right - width;
    place.rb.x = m_icon_right;
    m_icon->SetWndRect(place);
    const float takes = icon ? width + m_icon_gap : 0.f;
    const float by = std::exchange(m_icon_took, takes) - takes;
    for (CUIStatic* const beside : {m_rounds, static_cast<CUIStatic*>(m_fire_signs), m_fire_mode, m_jammed})
        if (beside)
            beside->MoveWndDelta(by, 0.f);
}

void CUIHudStatesWnd::ShowHazards(const std::array<ui::HudHazardView, size_t(ui::HudHazard::Count)>& hazards)
{
    using ui::HudDegree;
    for (size_t type = 0; type < m_hazards.size(); ++type)
    {
        SHazard& hazard = m_hazards[type];
        const ui::HudHazardView& now = hazards[type];
        if (!hazard.icon || hazard.shown == now)
            continue;
        hazard.shown = now;

        CUIStatic& icon = *hazard.icon;
        icon.SetColorAnimation(now.level == HudDegree::High && !now.scripted ? m_danger_animation.c_str() : nullptr,
            LA_CYCLIC | LA_TEXTURECOLOR);

        // An interface with a green sign and no white one shows nothing where nothing is felt.
        const auto& textures = hazard.textures;
        const bool idle = now.level == HudDegree::None;
        icon.Show(!idle || (!now.scripted && (textures[size_t(HudDegree::None)] || !textures[size_t(HudDegree::Low)])));

        constexpr u32 colors[] = {color_rgba(255, 255, 255, 255), color_rgba(0, 255, 0, 255), color_rgba(255, 255, 0, 255),
            color_rgba(255, 0, 0, 255)};
        const shared_str& texture = textures[size_t(now.level)];
        icon.SetTextureColor(texture ? hazard.color : colors[size_t(now.level)]);
        if (texture)
            icon.InitTexture(texture.c_str());
    }
}

void CUIHudStatesWnd::PaintHazards()
{
    m_binder.Show(ui::hud());
    for (const SHazard& hazard : m_hazards)
        if (hazard.icon && hazard.icon->IsShown())
            hazard.icon->Paint();
}

void CUIHudStatesWnd::Update()
{
    ui::Hud& hud = ui::hud();
    m_binder.Show(hud);

    FadeVital(m_health, m_health.value < vital_low);
    FadeVital(m_stamina, false);
    // The strength blinks while there is too little of it to run.
    if (m_stamina.bar && !hud.winded)
        m_stamina.bar->m_UIProgressItem.ResetColorAnimation();
    if (m_arrow)
    {
        m_arrow->SetNewValue(hud.needle);
        if (m_arrow_shadow)
            m_arrow_shadow->SetPos(m_arrow->GetPos());
    }
    CUIWindow::Update();
}
