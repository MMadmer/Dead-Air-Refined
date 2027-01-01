// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Hud/UIActorStateInfo.h"

#include "xrCore/Tuning.h"
#include "xrInterface/Views/Hud/UIHudLook.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/Cursor/UICursor.h"
#include "xrUICore/Hint/UIHint.h"
#include "xrUICore/ProgressBar/UIProgressBar.h"
#include "xrUICore/ProgressBar/UIProgressShape.h"
#include "xrUICore/XML/xrUIXmlParser.h"
#include "xrUICore/arrow/ui_arrow.h"

namespace
{
struct StateSigns
{
    std::array<float, 2> bleeding, radiation;
    void Read(const Tuning::Section& in)
    {
        in(bleeding, "bleeding");
        in(radiation, "radiation");
    }
};
const Tuning::Table<StateSigns> g_state_signs{"engine_hud_signs"};

struct StateBody
{
    float bleeds_from;
    void Read(const Tuning::Section& in) { in(bleeds_from, "bleeds_from"); }
};
const Tuning::Table<StateBody> g_state_body{"engine_hud_body"};

struct StateLook
{
    float sticks, dose_units;
    int most;
    std::array<shared_str, 4> dose_colors;
    void Read(const Tuning::Section& in)
    {
        in(sticks, "sticks", 1.f);
        in(most, "most");
        in(dose_units, "dose_units");
        in(dose_colors, "dose_colors");
    }
};
const Tuning::Table<StateLook> g_state_look{"engine_hud_look_body"};

// Of a bleeding and of a dose: 0 none, 1 to 3 how bad it is.
int state_degree(float value, const std::array<float, 2>& from)
{
    return value <= EPS ? 0 : value < from[0] ? 1 : value < from[1] ? 2 : 3;
}
} // namespace

// One of them: a bar, a ring, an arrow, up to three icons, whichever the layout has, and the hint over it.
class ui_actor_state_item final : public UIHintWindow
{
public:
    void init_from_xml(CUIXml& xml, pcstr path, bool critical)
    {
        if (!CUIXmlInit::InitWindow(xml, path, 0, this, critical))
            return;
        const XML_NODE stored_root = xml.GetLocalRoot();
        xml.SetLocalRoot(xml.NavigateToNode(path, 0));

        set_hint_text_ST(xml.Read("hint_text", 0, "no hint"));
        set_hint_delay(u32(xml.ReadAttribInt("hint_text", 0, "delay")));

        m_bar = UIHelper::CreateProgressBar(xml, "state_progress", this, false);
        m_ring = UIHelper::CreateProgressShape(xml, "progress_shape", this, false);
        for (auto [arrow, node] : {std::pair{&m_arrow, "arrow"}, std::pair{&m_arrow_shadow, "arrow_shadow"}})
        {
            if (!xml.NavigateToNode(node, 0))
                continue;
            *arrow = xr_new<UI_Arrow>();
            (*arrow)->init_from_xml(xml, node, this);
        }
        constexpr pcstr icons[] = {"icon", "icon2", "icon3"};
        for (size_t i = 0; i < std::size(icons); ++i)
        {
            m_icons[i] = UIHelper::CreateStatic(xml, icons[i], this, false);
            if (!m_icons[i])
                continue;
            m_magnitude = xml.ReadAttribFlt(icons[i], 0, "magnitude", 1.f);
            m_icons[i]->SetText("");
        }
        // It turns for a while after the value is another.
        StayAwake(m_arrow != nullptr);
        xml.SetLocalRoot(stored_root);
    }

    // All of them from 0 to 1.
    void Text(float value)
    {
        if (!m_icons[0])
            return;
        string32 text;
        xr_sprintf(text, "%d", clampr(int(value * m_magnitude + 0.49f), 0, g_state_look->most));
        m_icons[0]->SetText(text);
    }
    void Bar(float value)
    {
        if (m_bar)
            m_bar->SetProgressPos(value);
    }
    void Ring(float value)
    {
        if (m_ring)
            m_ring->SetPos(value);
    }
    // A bar in whole sticks; without one an arrow and a number.
    void Shield(float value)
    {
        const float sticks = g_state_look->sticks;
        if (m_bar)
            m_bar->SetProgressPos(std::floor(value * sticks) / sticks);
        else
        {
            m_pointed = value;
            Text(value);
        }
    }
    void Point(float value) { m_pointed = value; }

    // The one of the icons for `degree`, 1 to 3; 0: none of them.
    void Icon(int degree)
    {
        for (int i = 0; i < int(m_icons.size()); ++i)
            if (m_icons[i])
                m_icons[i]->Show(i + 1 == degree);
    }

    void Update() override
    {
        UIHintWindow::Update();
        if (!m_arrow)
            return;
        m_arrow->SetNewValue(m_pointed);
        if (m_arrow_shadow)
            m_arrow_shadow->SetPos(m_arrow->GetPos());
    }

    pcstr GetDebugType() override { return "ui_actor_state_item"; }

private:
    std::array<CUIStatic*, 3> m_icons{};
    CUIProgressBar* m_bar{};
    CUIProgressShape* m_ring{};
    UI_Arrow* m_arrow{};
    UI_Arrow* m_arrow_shadow{};
    float m_magnitude{1.f};
    float m_pointed{};
};

ui_actor_state_wnd::ui_actor_state_wnd() : CUIWindow("ui_actor_state_wnd") { StayAwake(true); }

ui_actor_state_wnd::~ui_actor_state_wnd() { xr_delete(m_hint_wnd); }

void ui_actor_state_wnd::init_from_xml(CUIXml& xml, pcstr path)
{
    const XML_NODE stored_root = xml.GetLocalRoot();
    CUIXmlInit::InitWindow(xml, path, 0, this);
    xml.SetLocalRoot(xml.NavigateToNode(path, 0));

    m_hint_wnd = UIHelper::CreateHint(xml, "hint_wnd");
    const auto item = [&](pcstr node, bool critical = false)
    {
        auto* const made = xr_new<ui_actor_state_item>();
        made->SetAutoDelete(true);
        AttachChild(made);
        made->set_hint_wnd(m_hint_wnd);
        made->init_from_xml(xml, node, critical);
        return made;
    };
    using ui::BodyShield;
    const auto shield = [&](BodyShield kind, pcstr node, bool critical = false)
    { m_shields[size_t(kind)] = item(node, critical); };

    m_satiety = item("stamina_state");
    m_health = item("health_state", true);
    m_bleeding = item("bleeding_state");
    m_radiation = item("radiation_state");
    m_armor = item("armor_state");
    m_main = item("main_sensor");
    shield(BodyShield::Fire, "fire_sensor", true);
    shield(BodyShield::Radiation, "radia_sensor", true);
    shield(BodyShield::Acid, "acid_sensor", true);
    shield(BodyShield::Psi, "psi_sensor", true);
    shield(BodyShield::Wound, "wound_sensor");
    shield(BodyShield::Bullet, "fire_wound_sensor");
    shield(BodyShield::Shock, "shock_sensor");
    shield(BodyShield::Power, "power_sensor");

    m_effects = UIHelper::CreateStatic(xml, "effects", this, false);
    if (m_effects)
    {
        m_effects_rows = xr_new<CUIItemFacts>("effects");
        m_effects_rows->SetAutoDelete(true);
        m_effects->AttachChild(m_effects_rows);
        m_effects_rows->InitFacts(xml, "effects:rows");
        m_effects_low = m_effects_rows->GetWndPos().y;
        m_effects_bottom = m_effects->GetWndPos().y + m_effects->GetHeight();
        m_effects->Show(false);
    }
    xml.SetLocalRoot(stored_root);

    ui::Body& body = ui::body();
    m_binder.Bind(body.satiety, [this](float satiety) { m_satiety->Bar(satiety); });
    m_binder.Bind(body.health, [this](float health) { m_health->Bar(health); });
    m_binder.Bind(body.bleeding, [this](float bleeding)
    {
        m_health->Icon(bleeding > g_state_body->bleeds_from ? 1 : 0);
        m_bleeding->Icon(state_degree(bleeding, g_state_signs->bleeding));
    });
    m_binder.Bind(body.dose, this, &ui_actor_state_wnd::ShowDose);
    m_binder.Bind(body.armor, [this](float condition) { m_armor->Bar(condition); });
    m_binder.Bind(body.armor_strength, [this](float strength) { m_armor->Text(strength); });
    m_binder.Bind(body.shields, this, &ui_actor_state_wnd::ShowShields);
    m_binder.Bind(body.radiation, [this](float dose) { m_main->Ring(dose); });
    m_binder.Bind(body.needle, [this](float needle) { m_main->Point(needle); });
    if (m_effects)
        m_binder.Bind(body.effects, this, &ui_actor_state_wnd::ShowEffects);
}

void ui_actor_state_wnd::ShowEffects(const xr_vector<ui::ItemFact>& effects)
{
    const bool any = m_effects_rows->ShowFacts(effects);
    m_effects->SetWndSize({m_effects_rows->FitWidth() + 2.f * m_effects_rows->GetWndPos().x,
        m_effects_rows->GetHeight() + 2.f * m_effects_low});
    // It grows upwards: the card of a thing hangs from the upper edge.
    m_effects->SetWndPos({m_effects->GetWndPos().x, m_effects_bottom - m_effects->GetHeight()});
    m_effects->Show(any && m_effects_room);
}

void ui_actor_state_wnd::RoomForEffects(const bool room)
{
    if (std::exchange(m_effects_room, room) != room && m_effects)
        ShowEffects(ui::body().effects);
}

// The dose is told only when it is measured: its hint the number, in the colour of the sign, and when.
void ui_actor_state_wnd::ShowDose(const ui::BodyDose& dose)
{
    const int degree = state_degree(dose.value, g_state_signs->radiation);
    m_radiation->Icon(degree);
    if (dose.value < 0.f)
    {
        m_radiation->set_hint_text_ST("st_da_measured_dose_none");
        return;
    }
    const u32 color = ui::hud_look::Color(g_state_look->dose_colors[size_t(degree)].c_str());
    string64 open;
    xr_sprintf(open, "%%c[255,%u,%u,%u]", color_get_R(color), color_get_G(color), color_get_B(color));
    string512 hint;
    xr_sprintf(hint, StringTable().translate("st_da_measured_dose_hint").c_str(), open,
        iFloor(dose.value * g_state_look->dose_units), "%c[default]",
        dose.when.c_str());
    m_radiation->set_hint_text(hint);
}

void ui_actor_state_wnd::ShowShields(const std::array<float, size_t(ui::BodyShield::Count)>& shields)
{
    for (size_t kind = 0; kind < m_shields.size(); ++kind)
        m_shields[kind]->Shield(shields[kind]);
}

void ui_actor_state_wnd::Update()
{
    m_binder.Show(ui::body());
    CUIWindow::Update();

    // The hint is no part of this window.
    HintSeen hint;
    if (m_hint_wnd && m_hint_wnd->is_visible())
    {
        const Fvector2 cursor = GetUICursor().GetCursorPosition();
        hint = {m_hint_wnd->get_text(), cursor.x, cursor.y};
    }
    Change(m_hint_seen, hint);
}

void ui_actor_state_wnd::Draw()
{
    CUIWindow::Draw();
    if (m_hint_wnd)
        m_hint_wnd->Draw();
}

void ui_actor_state_wnd::Show(bool status)
{
    CUIWindow::Show(status);
    if (m_hint_wnd && !status)
        m_hint_wnd->set_text(nullptr);
}
