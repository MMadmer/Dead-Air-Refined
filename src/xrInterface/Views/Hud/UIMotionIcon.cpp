// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Hud/UIMotionIcon.h"

#include "xrCore/Tuning.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/ProgressBar/UIProgressBar.h"
#include "xrUICore/ProgressBar/UIProgressShape.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
struct SeenGauge
{
    float pace;
    void Read(const Tuning::Section& in) { in(pace, "seen_pace"); }
};
const Tuning::Table<SeenGauge> g_seen_gauge{"engine_hud_look_map"};
} // namespace

void CUIMotionIcon::SGauge::Init(CUIXml& xml, pcstr path, CUIWindow* parent)
{
    // The bar goes first: what is no bar may be a ring.
    bar = UIHelper::CreateProgressBar(xml, path, parent, false);
    if (!bar)
        shape = UIHelper::CreateProgressShape(xml, path, parent, false);
}

void CUIMotionIcon::SGauge::Set(float share) const
{
    if (shape)
        shape->SetPos(share);
    else if (bar)
        bar->SetProgressPos(bar->GetRange_min() + share * (bar->GetRange_max() - bar->GetRange_min()));
}

CUIMotionIcon::CUIMotionIcon() : CUIStatic("Motion Icon")
{
    SetAutoDelete(true);
    StayAwake(true);

    CUIXml xml;
    xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "motion_icon.xml");
    m_round_map = CUIXmlInit::InitWindow(xml, "window", 0, this, false);
    if (m_round_map)
        m_relative_size = xml.ReadAttribFlt("window", 0, "rel_size", 1.f);
    else
        CUIXmlInit::InitStatic(xml, "background", 0, this, false);

    m_power = UIHelper::CreateProgressBar(xml, "power_progress", this, false);
    m_seen.Init(xml, "luminosity_progress", this);
    m_noise.Init(xml, "noise_progress", this);

    constexpr pcstr gaits[] = {"state_normal", "state_crouch", "state_creep", "state_climb", "state_run", "state_sprint"};
    static_assert(std::size(gaits) == std::tuple_size_v<decltype(m_gaits)>);
    for (size_t gait = 0; gait < std::size(gaits); ++gait)
        m_gaits[gait] = UIHelper::CreateStatic(xml, gaits[gait], this, false);

    ui::Hud& hud = ui::hud();
    m_binder.Bind(hud.gait, [this](ui::HudGait now)
    {
        for (size_t gait = 0; gait < m_gaits.size(); ++gait)
            if (m_gaits[gait])
                m_gaits[gait]->Show(gait == size_t(now));
    });
    m_binder.Bind(hud.stamina, [this](float stamina)
    {
        if (m_power)
            m_power->SetProgressPos(stamina * 100.f);
    });
    m_binder.Bind(hud.noise, [this](int noise) { m_noise.Set(clampr(float(noise) / 100.f, 0.f, 1.f)); });
}

void CUIMotionIcon::AttachToMinimap(const Frect& rect)
{
    Fvector2 size;
    rect.getsize(size);
    const Fvector2 middle{size.x * 0.5f, size.y * 0.5f};
    SetWndSize(size);
    SetWndPos(middle);

    size.mul(m_relative_size * UICore::get_current_kx());
    for (CUIProgressShape* const ring : {m_seen.shape, m_noise.shape})
    {
        if (!ring)
            continue;
        ring->SetWndSize(size);
        ring->SetWndPos(middle);
    }
}

void CUIMotionIcon::Update()
{
    m_binder.Show(ui::hud());
    CUIStatic::Update();

    const float left = ui::hud().Seen() - m_seen_now;
    if (!m_seen || left == 0.f)
        return;
    // A ring comes nearer the slower the less is left, a bar runs evenly.
    const float step = std::min(Device.fTimeDelta * g_seen_gauge->pace, 1.f);
    m_seen_now += m_seen.shape ? left * step : clampr(left, -step, step);
    m_seen.Set(m_seen_now);
}
